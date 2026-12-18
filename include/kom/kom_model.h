/* ***************************************************************
 *  kom_model.h   KOM 模型接口 1.0-rc1（ABI 0.1）-- C ABI
 *  -------------------------------------------------------------
 *  C99 起可用，按 C11 和 C++17 验证。规范正文在同目录的 README.md，细节以它为准；
 *  本文件的注释只留要点。热力学部分（KomThermoApi）待张舵确认，见那一节的说明。
 *  结构化数据的 CBOR 编解码在同目录的 kom_cbor.h（只有头文件）。
 *  一致性检查工具 komcheck 和测试用的热力学 testthermo 在 kRto 仓库的 sdk/kom/。
 *
 *  命名：类型 Kom*，宏与常量 KOM_*，入口 komGetModule。C 没有命名空间，
 *  所有公开标识符都带这个前缀，避免与其他库冲突。
 * ***************************************************************
 *
 * 一、总体形态
 *
 *   一个模型模块 = 一个动态库，只导出一个符号 komGetModule()，返回函数表
 *   KomModuleApi。平台只认这一种接口：C++ 内置模型、Python/pyomo 模型、
 *   CAPE-OPEN 单元都通过"实现本接口的适配模块"接入。
 *
 *   三个对象，职责不重叠：
 *
 *     KomModel    单元实例。输入是一份"配置文档"（CBOR），没有其它隐藏状态。
 *                 describe() 只读地回答"这份配置合不合法、对应的表单、端口、
 *                 初值方法是什么"；configure() 原子地接受或整体拒绝。
 *     KomProblem  buildProblem() 生成的方程组快照，承担求解期的全部计算
 *                 （残差、雅可比、生成初值、报表）。生成后与模型无关：
 *                 模型重新配置或销毁，已有 problem 照样可用。
 *     KomHost     平台提供给模型的服务：日志、取消、热力学。
 *
 *   KOM 1.0 没有求解服务。模型自带的求解（例如精馏初值里的 IPOPT）在模型内部完成；
 *   长时间的计算要定期查 isCancelled()，发现取消就返回 KOM_ERR_CANCELLED。
 *
 * 二、旧概念在这里的落点
 *
 *   超参数 / 参数     都是配置文档 parameters 里的字段，用 schema 的 "affects" 区分：
 *                     "topology" 只用于会改变端口数或热力学槽数的参数；
 *                     其余只改方程的参数一律是 "problem"。
 *   热力学槽          配置文档 slates 段，由平台填写（模型与界面只读）。
 *   EO 变量           KomProblem 的变量全集，固定哪些由平台决定。
 *   可固定变量        变量标志 KOM_VAR_FIXABLE；模型推荐的默认自由度规格用
 *                     KOM_VAR_DEFAULT_FIXED，保证新拖入的单元默认就是方阵。
 *   端口变量          KomPortMap 给出变量下标。单位是固定约定：K、kPa、kmol/h，
 *                     不由模型声明，也不靠 T、P、fi_xx 的命名识别。
 *   工艺规格          estimate() 的 settings，按 describe 结果里的 estimate schema 填写。
 *                     规格声明了对应的变量（spec.variable）且该变量已固定时，
 *                     平台用固定值填这个规格。
 *   初值生成参数      同上，属于 estimate() 的 settings，不是模型状态。
 *   模型数据          就是配置文档本身；模型私有、平台不解释的内容放在 "private" 段。
 *                     配置有版本号，旧版本由模型在 configure() 时升级（见"配置文档"）。
 *   语言              createModel() 时给定；换语言就重建实例（实例很轻）。
 *   状态机            只有两个状态：未配置 / 已配置。平台始终持有完整配置，
 *                     任何改动都是再调一次 configure()。
 *
 * 三、通用约定
 *
 *   - 字符串一律 UTF-8、以 NUL 结尾。下标一律从 0 开始。
 *   - 结构化数据（配置、describe / configure 的结果、moduleInfo、estimate 的设置、
 *     报表、热力学 describe）一律是 CBOR 字节串，按"四、数据"的约定。
 *     输入写成 (const uint8_t* data, size_t size)；输出写成两个出参
 *     (const uint8_t** data, size_t* size)，函数返回 KomStatus。
 *   - 平台传给模型的输入（字符串、CBOR、x、known、KomLogRecord 等）只在本次调用期间有效，
 *     模型需要保留就自己复制。例外是宿主和热力学的句柄、函数表，模型可以保存下来接着用：
 *       KomHost*、KomHostApi*        有效到用它创建的全部 KomModel 和它们建出的全部 KomProblem 都销毁；
 *       KomThermo*、KomThermoApi*    （acquireThermo 给出）有效到对应的 releaseThermo。
 *   - 模型返回的指针由返回它的对象持有：
 *       KomModuleApi*                （komGetModule 返回）有效到模块卸载；
 *       KomProblemApi*               （buildProblem 给出）有效到对应的 problem 销毁；
 *       KomModel 返回的数据           在同一实例的下一次调用或销毁前有效；
 *       KomProblem 的描述数组         在 problem 销毁前有效（problem 不可变）；
 *       report()、lastError()        在同一 problem 的下一次调用或销毁前有效；
 *       moduleInfo() 的数据           在模块卸载前有效。
 *   - 交给对方写的缓冲区由调用方分配：平台调模型时（残差、雅可比、x）由平台分配，模型调
 *     热力学服务时（性质、逸度系数、KomFlashResult 的组成和灵敏度）由模型分配。
 *   - 任何异常（C++ 异常、Python 异常）都不得穿过本接口，必须转成状态码。
 *   - 返回 KomStatus 的函数：0 成功，负数失败；没有"正数也算成功"的特例。
 *     失败的详情（短码、说明、涉及的方程、变量、热力学槽）由 lastError() /
 *     modelLastError() 给出，日志用 KomLogRecord。
 *   - 线程与全局状态：同一个 KomModel / KomProblem 同一时刻只被一个线程调用；
 *     平台可以并发调用不同的对象。模块不得持有跨实例共享的可变状态；
 *     进程级的资源（热力学引擎、许可证）只经平台的服务访问。
 *   - 确定性：同一份配置（规范形 CBOR）、同一输入，全部输出逐位相同，包括 x、残差、
 *     雅可比、估值、报表、describe 的结果。不得依赖时间、线程数、对象地址，
 *     或配置以外的随机种子。浮点环境（舍入模式、次正规数处理）由平台保证一致。
 *
 * 四、数据（CBOR，RFC 8949；全文见 README.md 的"数据"一节）
 *
 *   - 核心确定性编码（RFC 8949 §4.2.1）。平台把收到的数据统一规范化：非规范的写法
 *     改写，不拒收；不合下面约定的拒收，视为模型错误。平台交给模型的都是规范形。
 *   - 映射的键只许文本串，同一映射里不许重复；整数只许 int64；
 *     int 与 double 是不同的值，按字段类型取用（schema 的 "int" 是 int，"number" 是 double）。
 *   - 简单值只许 false、true、null。标签只许 tag 86（float64 小端类型化数组，内容原样保留）
 *     和 tag 40（行优先二维矩阵：40([[行, 列], 86(...)])，行列都大于 0；空矩阵写空数组）。
 *   - NaN 和 ±Inf：配置文档和 estimate 的设置里禁止，缺值用 null；结果里允许，
 *     NaN 统一写成 f97e00。-0.0 规范化为 0.0（tag 86 里的值原样保留）。
 *   - 给人看、给 AI 看时转成 JSON 视图：字节串 base64url 不带填充；NaN、±Inf 写成字符串；
 *     超出 ±(2^53-1) 的整数写成字符串；tag 86、tag 40 展开成数组。转回时按字段类型。
 *
 * 五、名称
 *
 *   变量名、方程名在实例内唯一，变量和方程各自一个命名空间，语法：
 *
 *     名字   = 段 ( "." 段 )*
 *     段     = 标识符 [ "[" 下标 ( "," 下标 )* "]" ]
 *     标识符 = [A-Za-z_][A-Za-z0-9_]*
 *     下标   = 整数 | 标识符 | 引号串        引号串 = "'" 字符* "'"，\' 和 \\ 转义
 *
 *   例如 Stage[3].T、Feed.F[C1]、x[1,'a b']。规范形里没有空白，整数不带前导零，
 *   下标只在不是标识符或整数时才加引号。适配层把原名映射到这个语法，映射确定且可逆。
 *
 * 六、目标平台与布局
 *
 *   - ABI 只为 64 位目标定义：Windows x64、Linux x86_64 / aarch64。结构按自然对齐（本文件用
 *     #pragma pack(push, 8) 包住，包含方之前的 #pragma pack 不影响它），函数按平台默认的
 *     C 调用约定（不要用 /Gv、/Gz 之类改默认调用约定）。文件末尾的静态断言核对各结构的大小和
 *     关键偏移，布局不对时编译就失败。
 *   - 入口 komGetModule 在本文件里以 C 链接声明。C++ 写的模块包含本文件以后照常用 KOM_EXPORT
 *     定义它，导出名就不带 C++ 名字修饰。
 *
 * 七、版本与扩展规则
 *
 *   - 每个函数表以 abi_version / struct_size 开头。小版本只在表尾追加函数指针，
 *     读取方按 struct_size 判断字段是否存在。
 *   - 大版本（KOM_ABI_MAJOR）不同即不兼容，平台拒绝加载。大版本为 0 是 rc 期间：
 *     小版本也必须完全一致（rc 之间可能不兼容）。定稿时改为 1.0。
 *   - 描述结构（KomVariable、KomConstraint、KomPortMap、KomErrorInfo、KomLogRecord）
 *     的布局在大版本内不变；1.0 以后不能再加字段。
 * *************************************************************** */
#ifndef KOM_MODEL_H
#define KOM_MODEL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#    define KOM_EXPORT __declspec(dllexport)
#else
#    define KOM_EXPORT __attribute__((visibility("default")))
#endif

/* 编译期断言：C++ 用 static_assert，C11 用 _Static_assert，更早的 C 用数组长度为负的 typedef */
#if defined(__cplusplus)
#    define KOM_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#    define KOM_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#else
#    define KOM_STATIC_ASSERT_CAT2(a, b) a##b
#    define KOM_STATIC_ASSERT_CAT(a, b) KOM_STATIC_ASSERT_CAT2(a, b)
#    define KOM_STATIC_ASSERT(cond, msg) typedef char KOM_STATIC_ASSERT_CAT(kom_static_assert_, __LINE__)[(cond) ? 1 : -1]
#endif

KOM_STATIC_ASSERT(sizeof(void*) == 8, "KOM ABI is defined for 64-bit targets only");

/* 结构按自然对齐：不受包含方之前的 #pragma pack 影响（与文件末尾的 pop 成对） */
#pragma pack(push, 8)

/* rc 期间：大版本 0，小版本 = rc 序号（1.0-rc1 即 0.1） */
#define KOM_ABI_MAJOR 0u
#define KOM_ABI_MINOR 1u
#define KOM_ABI_VERSION ((KOM_ABI_MAJOR << 16) | KOM_ABI_MINOR)

/* ---------------------------------------------------------------- */
/* 状态码                                                             */
/* ---------------------------------------------------------------- */

typedef int32_t KomStatus;

#define KOM_OK 0
#define KOM_ERR_INVALID_ARGUMENT (-1) /* 调用方传错了：空指针、长度不符、CBOR 不合约定 */
#define KOM_ERR_INVALID_CONFIG (-2)   /* 配置被拒绝，原因在结果的 errors 里 */
#define KOM_ERR_NOT_CONFIGURED (-3)   /* 还没有成功 configure 过 */
#define KOM_ERR_EVALUATION (-4)       /* 当前点无法计算（越出定义域），求解器应回退步长 */
#define KOM_ERR_THERMO (-5)           /* 热力学计算失败 */
#define KOM_ERR_UNSUPPORTED (-6)      /* 可选功能未实现 */
#define KOM_ERR_CANCELLED (-7)        /* 宿主请求取消 */
#define KOM_ERR_INTERNAL (-100)

/* 日志级别，数值与 ZLOG_LEVEL 一致 */
#define KOM_LOG_DEBUG 1
#define KOM_LOG_INFO 2
#define KOM_LOG_WARN 3
#define KOM_LOG_ERROR 4

/* ---------------------------------------------------------------- */
/* 诊断：最近一次失败的详情、结构化日志                                 */
/* ---------------------------------------------------------------- */

/* 最近一次失败调用的详情（lastError、modelLastError）。从没失败过时 status 为 KOM_OK，
 * code、message 为 ""，三个下标为 -1。 */
typedef struct KomErrorInfo {
    KomStatus status;    /* 与那次调用的返回值相同 */
    const char* code;    /* 机器可读的短码，如 "thermo"、"domain"、"singular"；没有时为 "" */
    const char* message; /* 说明，按创建时的语言 */
    int32_t constraint;  /* 方程下标，-1 表示无 */
    int32_t variable;    /* 变量下标，-1 表示无 */
    int32_t slate;       /* 热力学槽下标，-1 表示无 */
} KomErrorInfo;

/* 一条日志。平台自动附上单元、模型类型和版本，以 JSON Lines 输出。 */
typedef struct KomLogRecord {
    int32_t level;       /* KOM_LOG_* */
    KomStatus status;    /* 相关的状态码，没有时为 KOM_OK */
    const char* code;    /* 同 KomErrorInfo.code；没有时为 "" */
    const char* message; /* 按创建时的语言 */
    int32_t constraint;  /* -1 表示无 */
    int32_t variable;    /* -1 表示无 */
    int32_t slate;       /* -1 表示无 */
} KomLogRecord;

/* ---------------------------------------------------------------- */
/* 热力学服务（平台 -> 模型）                                           */
/*                                                                    */
/* 【待张舵确认】本节是 rc 状态，结构可能在 1.0 前改，见 README.md 的     */
/* "热力学"一节。待定的几项：                                           */
/*   M1  组成的定义域：允许有限负值，还是只允许非负                       */
/*   M2  合并调用或缓存：加合并调用的函数，还是要求平台缓存，或交给适配层 */
/*   M3  PS 闪蒸：要不要加 KOM_FLASH_PS                                  */
/*   M4  传递性质（黏度、导热系数、表面张力）的单位和导数要求              */
/*   M5  焓的参考态和理想气体部分                                        */
/*   M6  热力学槽的身份：describe 里的身份字段，配置能否覆盖 BIP、Cp      */
/*   M7  闪蒸结果的约定和诊断：相数、存在标志、状态字段，灵敏度的排法     */
/*   M8  失败语义：失败必须返回负状态码，要不要细分                       */
/*   M13 相的标识：沿用 汽=0、液=1；数值初始化 ABI 用相反的约定，由适配层转换 */
/*                                                                    */
/* 接口单位固定：T [K]，P [kPa]，组成 n 为各组分物质的量（任意正比例尺度，  */
/* 函数返回的是每 kmol 混合物的强度性质），焓 [kJ/kmol]，熵 [kJ/(kmol*K)]， */
/* 摩尔体积 [m3/kmol]。导数一律按行排列 (d/dT, d/dP, d/dn_0 .. d/dn_{nc-1})，*/
/* 即每个性质占 2+nc 个 double。导数指针传 NULL 表示不需要导数。            */
/* ---------------------------------------------------------------- */

typedef struct KomThermo KomThermo; /* 不透明，由平台持有 */

#define KOM_PHASE_VAPOR 0
#define KOM_PHASE_LIQUID 1

#define KOM_PROP_ENTHALPY 0
#define KOM_PROP_ENTROPY 1
#define KOM_PROP_MOLAR_VOLUME 2
#define KOM_PROP_HEAT_CAPACITY 3
#define KOM_PROP_VISCOSITY 4             /* 传递性质，可能不提供导数 */
#define KOM_PROP_THERMAL_CONDUCTIVITY 5  /* 同上 */
#define KOM_PROP_SURFACE_TENSION 6       /* 同上 */

#define KOM_FLASH_TP 0  /* spec1 = T, spec2 = P */
#define KOM_FLASH_PH 1  /* spec1 = P, spec2 = H */
#define KOM_FLASH_PVF 2 /* spec1 = P, spec2 = 汽化率 */
#define KOM_FLASH_TVF 3 /* spec1 = T, spec2 = 汽化率 */

typedef struct KomFlashResult {
    double temperature;
    double pressure;
    double vapor_fraction;
    double* liquid_composition; /* 调用 flash 的模型分配 nc 个，摩尔分率 */
    double* vapor_composition;  /* 调用 flash 的模型分配 nc 个，摩尔分率 */
    /* 可选：输出 (T, P, vf, x[nc], y[nc]) 对输入 (spec1, spec2, n[nc]) 的
     * 灵敏度，行优先 (3+2nc) x (2+nc)；调用 flash 的模型分配，传 NULL 表示不需要。 */
    double* sensitivity;
} KomFlashResult;

typedef struct KomThermoApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 本热力学槽的组分个数 */
    int32_t (*componentCount)(KomThermo* thermo);

    /* 组分元数据与能力，CBOR（诊断记法）：
     * {"package": "PR",
     *  "components": [{"alias": "C1", "name": "Methane", "cas": "74-82-8", "mw": 16.043,
     *                  "tc": 190.56, "pc": 4599.0, "omega": 0.011}, ...],
     *  "properties": [0, 1, 2, 3], "derivatives": [0, 1, 2, 3], "flash": [0, 1, 2, 3]}
     * mw、tc、pc、omega 是 double；三个列表是 int。数据在该 thermo 句柄释放前有效。 */
    KomStatus (*describe)(KomThermo* thermo, const uint8_t** data, size_t* size);

    /* 单相性质。values[nprops]；d_values 为 nprops*(2+nc) 或 NULL。
     * 请求了某性质的导数而热力学给不出时返回 KOM_ERR_UNSUPPORTED。 */
    KomStatus (*phaseProperties)(KomThermo* thermo, int32_t phase, double temperature,
                                 double pressure, const double* n, int32_t nprops,
                                 const int32_t* prop_ids, double* values, double* d_values);

    /* ln 逸度系数。ln_phi[nc]；d_ln_phi 为 nc*(2+nc) 或 NULL。 */
    KomStatus (*lnFugacityCoefficients)(KomThermo* thermo, int32_t phase, double temperature,
                                        double pressure, const double* n, double* ln_phi,
                                        double* d_ln_phi);

    /* 闪蒸。flash_type 为 KOM_FLASH_*；n 为进料组成。 */
    KomStatus (*flash)(KomThermo* thermo, int32_t flash_type, double spec1, double spec2,
                       const double* n, KomFlashResult* result);
} KomThermoApi;

/* ---------------------------------------------------------------- */
/* 宿主服务（平台 -> 模型）。每个单元实例一个 KomHost，它和 KomHostApi 表   */
/* 的生命周期覆盖该单元的所有 KomModel 与 KomProblem。                    */
/* ---------------------------------------------------------------- */

typedef struct KomHost KomHost; /* 不透明，由平台持有 */

typedef struct KomHostApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 结构化日志，代替模型自己写 stdout / stderr。record 只在本次调用内有效。 */
    void (*log)(KomHost* host, const KomLogRecord* record);

    /* 长时间计算（生成初值、模型内部的求解）应定期检查；非 0 表示用户要求取消，
     * 模型应尽快返回 KOM_ERR_CANCELLED。 */
    int32_t (*isCancelled)(KomHost* host);

    /* 取得配置文档里第 slate_index 个热力学槽的热力学对象。
     * 同一热力学槽在平台内共享；用完必须 releaseThermo。*api 和 *thermo 有效到那次 releaseThermo。 */
    KomStatus (*acquireThermo)(KomHost* host, int32_t slate_index, const KomThermoApi** api,
                               KomThermo** thermo);
    void (*releaseThermo)(KomHost* host, KomThermo* thermo);
} KomHostApi;

/* ---------------------------------------------------------------- */
/* 方程组（模型 -> 平台 / 求解器）                                       */
/* ---------------------------------------------------------------- */

typedef struct KomProblem KomProblem; /* 不透明，由模型持有 */

#define KOM_VAR_FIXABLE (1u << 0)       /* 在"可固定变量"页列出，供用户勾选 */
#define KOM_VAR_DEFAULT_FIXED (1u << 1) /* 模型推荐的默认规格；initial 即默认固定值 */

#define KOM_CON_LINEAR (1u << 0) /* 线性约束：雅可比为常数、Hessian 贡献为 0 */

typedef struct KomVariable {
    const char* name;        /* 按"五、名称"的语法，实例内唯一（CU 表达式要引用） */
    const char* description; /* 按创建时的语言 */
    const char* dimension;   /* 量纲，取自平台量纲表；无量纲为 "" */
    const char* unit;        /* 单位，取自平台单位表；无量纲为 "" */
    double lower;
    double upper;
    double initial; /* 模型给的默认初值 */
    double nominal; /* 典型量级，供求解器缩放；0 表示不知道 */
    uint32_t flags; /* KOM_VAR_* */
} KomVariable;

typedef struct KomConstraint {
    const char* name;        /* 按"五、名称"的语法，实例内唯一 */
    const char* description; /* 按创建时的语言 */
    const char* dimension;   /* 残差的量纲，取自平台量纲表；无量纲为 "" */
    const char* unit;        /* 残差的单位，取自平台单位表；无量纲为 "" */
    double lower;            /* 等式约束 lower == upper == 0 */
    double upper;
    double nominal;          /* 残差的典型量级，供缩放和诊断；0 表示不知道 */
    uint32_t flags;          /* KOM_CON_* */
    const char* formula;     /* 可读的方程式，只供显示和诊断，平台不解析；可以为 NULL */
} KomConstraint;

/* 端口到变量的映射。端口本身（名称、方向、所用热力学槽）由 describe 结果的
 * topology 给出，这里只给变量下标，三个都必须是有效下标（没有压力变量的
 * 外部单元，由桥接模块补一个固定的 P 变量）。单位固定：K、kPa、kmol/h。 */
typedef struct KomPortMap {
    int32_t port;                   /* topology.ports 里的下标 */
    int32_t temperature;            /* 变量下标 */
    int32_t pressure;               /* 变量下标 */
    int32_t component_count;        /* = 所用热力学槽的组分数 */
    const int32_t* component_flows; /* 每个组分的摩尔流量变量下标 */
} KomPortMap;

typedef struct KomProblemApi {
    uint32_t abi_version;
    uint32_t struct_size;

    void (*destroy)(KomProblem* problem);

    /* ---- 结构（problem 生命周期内不变，返回个数，数组由 problem 持有） ---- */
    int32_t (*variables)(KomProblem* problem, const KomVariable** out);
    int32_t (*constraints)(KomProblem* problem, const KomConstraint** out);
    int32_t (*ports)(KomProblem* problem, const KomPortMap** out);
    /* 约束雅可比的稀疏结构，COO；返回非零元个数 */
    int32_t (*jacobianStructure)(KomProblem* problem, const int32_t** rows, const int32_t** cols);

    /* ---- 计算：先 setX，再任意次 eval*（模型可在两次 setX 之间缓存热力学结果） ---- */
    KomStatus (*setX)(KomProblem* problem, const double* x);
    KomStatus (*evalConstraints)(KomProblem* problem, double* values);
    KomStatus (*evalJacobian)(KomProblem* problem, double* values);

    /* ---- 可选：目标函数（单元模型一般没有，目标由平台在流程层定义） ---- */
    int32_t (*objectiveGradientStructure)(KomProblem* problem, const int32_t** cols);
    KomStatus (*evalObjective)(KomProblem* problem, double* value);
    KomStatus (*evalObjectiveGradient)(KomProblem* problem, double* values);

    /* ---- 可选：拉格朗日函数 Hessian。第一期平台不调用，模型可以填 NULL ----
     * L = obj_factor * f(x) + sum_i lambda[i] * c_i(x)，只填下三角 (row >= col)。
     * 两个指针都为 NULL 表示不提供，求解器退回拟牛顿。 */
    int32_t (*hessianStructure)(KomProblem* problem, const int32_t** rows, const int32_t** cols);
    KomStatus (*evalHessian)(KomProblem* problem, double obj_factor, const double* lambda,
                             double* values);

    /* ---- 生成初值 ----
     * settings       CBOR，按 describe 结果的 estimate schema 填写：
     *                {"method": "...", "options": {...}, "specs": {"RefluxRatio": 3.0}}
     *                specs 的值是 double。规格声明了 variable 且该变量已固定时，平台用固定值填。
     * known[i] != 0  x[i] 是给定值（已固定的变量、上游流股、用户锁定的初值），
     *                模型必须原样保留；known[i] == 0 的 x[i] 是起点，由模型改写。
     * 平台会核对 known 为真的位置是否被改动，改动视为模型错误。
     * 模型没有初值方法时返回 KOM_ERR_UNSUPPORTED，平台就用变量的 initial
     * （以及 known 的给定值）作起点。 */
    KomStatus (*estimate)(KomProblem* problem, const uint8_t* settings, size_t settings_size,
                          const uint8_t* known, double* x);

    /* ---- 可选：报表（describe 结果的 reports 里声明的名字），在点 x 处计算 ----
     * 输出 CBOR：{"columns": [{"name": "T", "unit": "K"}, ...], "rows": [[...], ...]}，
     * 数值是 double。 */
    KomStatus (*report)(KomProblem* problem, const char* name, const double* x,
                        const uint8_t** data, size_t* size);

    /* ---- 必需：本 problem 最近一次失败调用的详情（见 KomErrorInfo） ---- */
    KomStatus (*lastError)(KomProblem* problem, const KomErrorInfo** out);
} KomProblemApi;

/* ---------------------------------------------------------------- */
/* 模型（平台 -> 模型）                                                 */
/* ---------------------------------------------------------------- */

typedef struct KomModel KomModel; /* 不透明，由模型持有 */

/* describe() / configure() 的结果，CBOR（诊断记法）：
 *
 * {
 *   "ok": true,
 *   "errors": [{"path": "parameters.FeedStage[1]", "message": "..."}],
 *   "config": {"version": 2,                 // 升级、补全默认值后的配置
 *              "parameters": { ... },
 *              "private": { ... }},          // 省略表示不变；slates 不归模型，平台原样保留
 *   "schema": [                              // 本配置下的参数表单，已按当前取值算好
 *     {"name": "Specification", "label": "...", "type": "enum",
 *      "options": [{"value": "Duty", "label": "..."}], "default": "Duty",
 *      "affects": "problem", "group": "...", "visible": true, "description": "..."},
 *     {"name": "FeedStage", "type": "array", "items": {"type": "int", "min": 1},
 *      "length": 2, "affects": "problem"},
 *     {"name": "Efficiency", "type": "number", "dimension": "", "unit": "",
 *      "min": 0.0, "max": 1.0}
 *   ],   // type: bool|int|number|string|enum|array|bytes|vector|matrix
 *        // number 是 double，vector 是 tag 86，matrix 是 tag 40
 *        // affects: topology 只用于改变端口数或热力学槽数的参数，其余是 problem
 *   "topology": {
 *     "ports": [{"name": "Feed", "direction": "in", "slate": 0},
 *               {"name": "Product", "direction": "out", "slate": 0}],
 *     "slates": 1
 *   },
 *   "estimate": {                            // estimate() 的 settings 表单
 *     "methods": [{"name": "default", "label": "...",
 *                  "options": [ ...同 schema 字段... ],
 *                  "specs": [{"name": "Duty", "dimension": "power", "unit": "kJ/h",
 *                             "variable": "Q", "default": 0.0}]}]
 *   },                                       // spec.variable：对应的变量（可省略）
 *   "reports": [{"name": "Profile", "title": "...", "display": "table"}]
 * }
 *
 * 配置文档：
 *
 * {
 *   "version": 2,
 *   "parameters": {"Specification": "Duty", "FeedStage": [10, 20]},
 *   "slates": [{"id": "Main", "package": "PR", "components": ["C1", "C2"]}],
 *   "private": { ...模型私有，平台原样保存，定制编辑器可以写... }
 * }
 *
 * 各段的归属：parameters 由模型定义、规范化；slates 由平台按单元绑定的热力学槽
 * 填写，模型和界面只读；private 由模型（及其定制编辑器）定义，平台不解释。
 *
 * 版本：version 是模型定义的整数，缺省时视为 1；moduleInfo 里声明当前的 config_version。
 * 收到旧版本时模型负责升级，结果的 config 给出升级后的 version、parameters，private 要改时
 * 一并给出；configure 成功后平台用它替换自己保存的那份。收到比自己新的版本时
 * 拒绝（KOM_ERR_INVALID_CONFIG，errors 里写明 "version"）。
 * 配置和结果里的 config 段按配置的规则：不许 NaN 和 ±Inf。
 */
typedef struct KomModuleApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 模块信息，可在创建任何实例之前调用。CBOR：
     * {"vendor": "...", "version": "2.1.0",
     *  "models": [{"type": "Heater", "name": "...", "description": "...", "category": "...",
     *              "config_version": 2,
     *              "icon": h'<svg ...>...</svg>',            // SVG 的 UTF-8 字节，可省略
     *              "ports": [{"name": "Feed", "x": 0.0, "y": 0.5}, ...],
     *              "doc": "docs/Heater.md",                   // 包内说明的相对路径，可省略
     *              "editor": {"command": "editors/HeaterEditor.exe", "protocol": 1}}]}
     * ports 是端口在图标上的默认位置：相对图标外框归一化，范围 [0,1]，原点在左上角
     * （与 SVG 一致）；没列的端口由平台按方向排在左边或右边。
     * editor 可省略，省略时平台用通用表单；第一期的定制编辑器是独立程序，用标准输入输出
     * 交换 JSON。数据在模块卸载前有效。 */
    KomStatus (*moduleInfo)(const char* language, const uint8_t** data, size_t* size);

    KomStatus (*createModel)(const char* type, const char* language, KomHost* host,
                             const KomHostApi* host_api, KomModel** out);
    /* host、host_api 模型可以保存：有效到用它创建的全部 KomModel 和它们建出的全部 KomProblem 都销毁 */
    void (*destroyModel)(KomModel* model);

    /* 只读：对一份（可能不完整的）配置给出结果，不改变实例。界面编辑过程中反复调用它
     * 来刷新表单、校验输入。配置不合法不算调用失败：返回 KOM_OK，结果的 ok 为 false。
     * 只有内部错误才返回负数，详情见 modelLastError。 */
    KomStatus (*describe)(KomModel* model, const uint8_t* config, size_t config_size,
                          const uint8_t** result, size_t* result_size);

    /* 原子地应用配置：成功则实例进入"已配置"，结果同 describe；失败返回
     * KOM_ERR_INVALID_CONFIG（结果照样给出，errors 写明原因），实例保持原来的配置不变。 */
    KomStatus (*configure)(KomModel* model, const uint8_t* config, size_t config_size,
                           const uint8_t** result, size_t* result_size);

    /* 按当前配置生成方程组快照。未配置时返回 KOM_ERR_NOT_CONFIGURED。
     * *api 和 *out 有效到 (*api)->destroy(*out)。 */
    KomStatus (*buildProblem)(KomModel* model, const KomProblemApi** api, KomProblem** out);

    /* 必需：本实例最近一次失败调用（describe、configure、buildProblem）的详情 */
    KomStatus (*modelLastError)(KomModel* model, const KomErrorInfo** out);
} KomModuleApi;

/* 模块唯一的导出符号。host_abi_version 为平台编译时的 KOM_ABI_VERSION。
 * 大版本不一致时返回 NULL；大版本为 0（rc）时小版本也必须一致。 */
typedef const KomModuleApi* (*KomGetModuleFn)(uint32_t host_abi_version);

#define KOM_ENTRY_SYMBOL "komGetModule"

#pragma pack(pop)

/* 入口的声明（C 链接）。C++ 写的模块包含本文件以后用 KOM_EXPORT 定义 komGetModule 即可，
 * 不用另加 extern "C"：先有这里的 C 链接声明，定义也就是 C 链接，导出名不带名字修饰。
 * 宿主不定义它，这个声明对宿主没有作用；不要它时在包含前定义 KOM_NO_ENTRY_DECLARATION。 */
#ifndef KOM_NO_ENTRY_DECLARATION
KOM_EXPORT const KomModuleApi* komGetModule(uint32_t host_abi_version);
#endif

/* 布局核对（64 位、自然对齐）。改了结构而这里没跟着改，或者包含方改了对齐，编译就失败 */
KOM_STATIC_ASSERT(sizeof(KomErrorInfo) == 40 && offsetof(KomErrorInfo, code) == 8 &&
                      offsetof(KomErrorInfo, constraint) == 24 && offsetof(KomErrorInfo, slate) == 32,
                  "KOM ABI: KomErrorInfo layout");
KOM_STATIC_ASSERT(sizeof(KomLogRecord) == 40 && offsetof(KomLogRecord, code) == 8 &&
                      offsetof(KomLogRecord, constraint) == 24 && offsetof(KomLogRecord, slate) == 32,
                  "KOM ABI: KomLogRecord layout");
KOM_STATIC_ASSERT(sizeof(KomFlashResult) == 48 && offsetof(KomFlashResult, liquid_composition) == 24 &&
                      offsetof(KomFlashResult, sensitivity) == 40,
                  "KOM ABI: KomFlashResult layout");
KOM_STATIC_ASSERT(sizeof(KomVariable) == 72 && offsetof(KomVariable, lower) == 32 &&
                      offsetof(KomVariable, nominal) == 56 && offsetof(KomVariable, flags) == 64,
                  "KOM ABI: KomVariable layout");
KOM_STATIC_ASSERT(sizeof(KomConstraint) == 72 && offsetof(KomConstraint, lower) == 32 &&
                      offsetof(KomConstraint, flags) == 56 && offsetof(KomConstraint, formula) == 64,
                  "KOM ABI: KomConstraint layout");
KOM_STATIC_ASSERT(sizeof(KomPortMap) == 24 && offsetof(KomPortMap, component_count) == 12 &&
                      offsetof(KomPortMap, component_flows) == 16,
                  "KOM ABI: KomPortMap layout");
KOM_STATIC_ASSERT(sizeof(KomThermoApi) == 48 && offsetof(KomThermoApi, componentCount) == 8 &&
                      offsetof(KomThermoApi, flash) == 40,
                  "KOM ABI: KomThermoApi layout");
KOM_STATIC_ASSERT(sizeof(KomHostApi) == 40 && offsetof(KomHostApi, log) == 8 &&
                      offsetof(KomHostApi, releaseThermo) == 32,
                  "KOM ABI: KomHostApi layout");
KOM_STATIC_ASSERT(sizeof(KomProblemApi) == 136 && offsetof(KomProblemApi, destroy) == 8 &&
                      offsetof(KomProblemApi, estimate) == 112 && offsetof(KomProblemApi, lastError) == 128,
                  "KOM ABI: KomProblemApi layout");
KOM_STATIC_ASSERT(sizeof(KomModuleApi) == 64 && offsetof(KomModuleApi, moduleInfo) == 8 &&
                      offsetof(KomModuleApi, modelLastError) == 56,
                  "KOM ABI: KomModuleApi layout");

#ifdef __cplusplus
}
#endif

#endif /* KOM_MODEL_H */
