/* ***************************************************************
 *  kom_model.h   KOM 模型接口 v1 草案 -- 纯 C99 ABI
 *  -------------------------------------------------------------
 *  不兼容旧 xOptModelT / xOptProblemT，按"最清爽"的方式重新设计。
 *  命名：新版本统一用 k 前缀。类型 Kom*，宏与常量 KOM_*，入口 komGetModule。
 *  C 没有命名空间，所有公开标识符都带这个前缀，避免与其他库冲突。
 * ***************************************************************
 *
 * 一、总体形态
 *
 *   一个模型模块 = 一个动态库，只导出一个符号 komGetModule()，返回函数表
 *   KomModuleApi。平台只认这一种接口：C++ 内置模型、Python/pyomo 模型、
 *   CAPE-OPEN 单元都通过"实现本接口的适配模块"接入，平台内部不再有
 *   BlackBox / Python / Sym / ProblemWithDesc 多条路径。
 *
 *   三个对象，职责不重叠：
 *
 *     KomModel    单元实例。输入是一份"配置文档"(JSON)，没有其它隐藏状态。
 *                 describe() 只读地回答"这份配置合不合法、对应的表单、端口、
 *                 初值方法是什么"；configure() 原子地接受或整体拒绝。
 *     KomProblem  buildProblem() 生成的方程组快照，承担求解期的全部计算
 *                 （残差、雅可比、可选 Hessian、生成初值、报表）。生成后与
 *                 模型无关：模型重新配置或销毁，已有 problem 照样可用。
 *     KomHost     平台提供给模型的服务：日志、取消、热力学。
 *
 * 二、旧文档概念在这里的落点
 *
 *   超参数 / 参数     都是配置文档 parameters 里的字段，用 schema 的
 *                     "affects" 区分："topology"(决定端口/热力学槽个数)、
 *                     "problem"(决定变量与方程)。不再需要两套 get/set。
 *   热力学槽          配置文档 slates 段，由平台填写（模型与界面只读）。
 *   EO 变量           KomProblem 的变量全集，固定哪些由平台决定。
 *   可固定变量        变量标志 KOM_VAR_FIXABLE；模型推荐的默认自由度规格
 *                     用 KOM_VAR_DEFAULT_FIXED，保证新拖入的单元默认就是方阵。
 *   端口变量          KomPortMap 给出变量下标，单位固定为 K / kPa / kmol/h，
 *                     不再靠 T、P、fi_xx 的命名约定识别。
 *   工艺规格          estimate() 的 settings 参数，按 describe 结果里的
 *                     estimate schema 填写；可声明对应的 EO 变量。
 *   初值生成参数      同上，属于 estimate() 的 settings，不是模型状态。
 *   模型数据          就是配置文档本身；模型私有、平台不解释的内容放在
 *                     配置文档的 "private" 段，平台原样保存。不需要 dump/load。
 *   语言              createModel() 时给定；换语言就重建实例（实例很轻）。
 *   状态机            只有两个状态：未配置 / 已配置。没有"退回"与"快进"：
 *                     平台始终持有完整配置，任何改动都是再调一次 configure()。
 *
 * 三、通用约定
 *
 *   - 字符串一律 UTF-8、以 NUL 结尾。下标一律从 0 开始。
 *   - 传入模型的指针只在本次调用期间有效，模型需要保留就自己复制。
 *   - 模型返回的指针由返回它的对象持有：
 *       KomModel 返回的字符串  在同一实例的下一次调用或销毁前有效；
 *       KomProblem 的描述数组  在 problem 销毁前有效（problem 不可变）；
 *       report() 返回的字符串  在同一 problem 的下一次 report() 或销毁前有效。
 *   - 任何异常（C++ 异常、Python 异常）都不得穿过本接口，必须转成状态码。
 *   - 线程：同一个 KomModel / KomProblem 同一时刻只被一个线程调用；不同对象
 *     之间相互独立，可以并发。
 *   - 返回 KomStatus 的函数：0 成功，负数失败；没有"正数也算成功"的特例。
 *
 * 四、扩展规则
 *
 *   每个函数表以 abi_version / struct_size 开头。小版本只在表尾追加字段，
 *   读取方按 struct_size 判断字段是否存在；大版本(KOM_ABI_MAJOR)变化即不兼容，
 *   平台拒绝加载。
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

#define KOM_ABI_MAJOR 1u
#define KOM_ABI_MINOR 0u
#define KOM_ABI_VERSION ((KOM_ABI_MAJOR << 16) | KOM_ABI_MINOR)

/* ---------------------------------------------------------------- */
/* 状态码                                                             */
/* ---------------------------------------------------------------- */

typedef int32_t KomStatus;

#define KOM_OK 0
#define KOM_ERR_INVALID_ARGUMENT (-1) /* 调用方传错了：空指针、长度不符 */
#define KOM_ERR_INVALID_CONFIG (-2)   /* 配置被拒绝，原因在结果 JSON 的 errors 里 */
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
/* 热力学服务（平台 -> 模型）                                           */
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
    double* liquid_composition; /* 调用方分配 nc 个，摩尔分率 */
    double* vapor_composition;  /* 调用方分配 nc 个，摩尔分率 */
    /* 可选：输出 (T, P, vf, x[nc], y[nc]) 对输入 (spec1, spec2, n[nc]) 的
     * 灵敏度，行优先 (3+2nc) x (2+nc)；调用方分配，传 NULL 表示不需要。 */
    double* sensitivity;
} KomFlashResult;

typedef struct KomThermoApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 本热力学槽的组分个数 */
    int32_t (*componentCount)(KomThermo* thermo);

    /* 组分元数据与能力，JSON：
     * {"package":"PR",
     *  "components":[{"alias":"C1","name":"Methane","cas":"74-82-8","mw":16.043,
     *                 "tc":190.56,"pc":4599.0,"omega":0.011}, ...],
     *  "properties":[0,1,2,3], "derivatives":[0,1,2,3], "flash":[0,1,2,3]}
     * 返回的字符串在该 thermo 句柄释放前有效。 */
    const char* (*describe)(KomThermo* thermo);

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
/* 宿主服务（平台 -> 模型）。每个单元实例一个 KomHost，生命周期覆盖该单元   */
/* 的所有 KomModel 与 KomProblem。                                      */
/* ---------------------------------------------------------------- */

typedef struct KomHost KomHost; /* 不透明，由平台持有 */

typedef struct KomHostApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 打印到平台日志/控制台，代替模型自己重定向 stdout。 */
    void (*log)(KomHost* host, int32_t level, const char* message);

    /* 长时间计算（生成初值等）应定期检查；非 0 表示用户要求取消。 */
    int32_t (*isCancelled)(KomHost* host);

    /* 取得配置文档里第 slate_index 个热力学槽的热力学对象。
     * 同一热力学槽在平台内共享；用完必须 releaseThermo。 */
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
    const char* name;        /* 实例内唯一，合法标识符（CU 表达式要引用） */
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
    const char* name;
    const char* description;
    double lower; /* 等式约束 lower == upper == 0 */
    double upper;
    uint32_t flags; /* KOM_CON_* */
} KomConstraint;

/* 端口到变量的映射。端口本身（名称、方向、所用热力学槽）由 describe 结果的
 * topology 给出，这里只给变量下标。单位固定：K、kPa、kmol/h。 */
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

    /* ---- 可选：拉格朗日函数 Hessian ----
     * L = obj_factor * f(x) + sum_i lambda[i] * c_i(x)，只填下三角 (row >= col)。
     * 两个指针都为 NULL 表示不提供，求解器退回拟牛顿。 */
    int32_t (*hessianStructure)(KomProblem* problem, const int32_t** rows, const int32_t** cols);
    KomStatus (*evalHessian)(KomProblem* problem, double obj_factor, const double* lambda,
                             double* values);

    /* ---- 生成初值 ----
     * settings_json  按 describe 结果的 estimate schema 填写：
     *                {"method":"...","options":{...},"specs":{"RefluxRatio":3.0}}
     * known[i] != 0  x[i] 是给定值（已固定的变量、上游流股、用户锁定的初值），
     *                模型必须原样保留；known[i] == 0 的 x[i] 是起点，由模型改写。
     * 平台会核对 known 为真的位置是否被改动，改动视为模型错误。 */
    KomStatus (*estimate)(KomProblem* problem, const char* settings_json, const uint8_t* known,
                          double* x);

    /* ---- 可选：报表（describe 结果的 reports 里声明的名字），在点 x 处计算 ----
     * 返回 JSON：{"columns":[{"name":"T","unit":"K"},...],"rows":[[...],...]} */
    const char* (*report)(KomProblem* problem, const char* name, const double* x);
} KomProblemApi;

/* ---------------------------------------------------------------- */
/* 模型（平台 -> 模型）                                                 */
/* ---------------------------------------------------------------- */

typedef struct KomModel KomModel; /* 不透明，由模型持有 */

/* describe() / configure() 返回的结果 JSON：
 *
 * {
 *   "ok": true,
 *   "errors": [{"path": "parameters.FeedStage[1]", "message": "..."}],
 *   "config": {"parameters": { ...补全默认值后的参数... }},   // 只回 parameters 段
 *                                                         // slates、private 不归模型规范化，平台原样保留
 *   "schema": [                          // 本配置下的参数表单，已按当前取值算好
 *     {"name": "Specification", "label": "...", "type": "enum",
 *      "options": [{"value": "Duty", "label": "..."}], "default": "Duty",
 *      "affects": "problem", "group": "...", "visible": true, "description": "..."},
 *     {"name": "FeedStage", "type": "array", "items": {"type": "int", "min": 1},
 *      "length": 2, "affects": "problem"},
 *     {"name": "Efficiency", "type": "number", "dimension": "", "unit": "",
 *      "min": 0, "max": 1}
 *   ],                                   // type: bool|int|number|string|enum|array
 *   "topology": {
 *     "ports": [{"name": "Feed", "direction": "in", "slate": 0},
 *               {"name": "Product", "direction": "out", "slate": 0}],
 *     "slates": 1
 *   },
 *   "estimate": {                        // estimate() 的 settings 表单
 *     "methods": [{"name": "default", "label": "...",
 *                  "options": [ ...同 schema 字段... ],
 *                  "specs": [{"name": "Duty", "dimension": "power", "unit": "kJ/h",
 *                             "variable": "Q", "default": 0}]}]
 *   },                                   // spec.variable：对应的 EO 变量（可省略）
 *   "reports": [{"name": "Profile", "title": "...", "display": "table"}]
 * }
 *
 * 配置文档：
 *
 * {
 *   "parameters": { "Specification": "Duty", "FeedStage": [10, 20] },
 *   "slates": [{"id": "Main", "package": "PR", "components": ["C1", "C2"]}],
 *   "private": { ...模型私有，平台原样保存，定制界面可以写... }
 * }
 *
 * 三段的归属：parameters 由模型定义、规范化；slates 由平台按单元绑定的热力学槽
 * 填写，模型和界面只读；private 由模型（及其定制界面）定义，平台不解释、原样保存。
 */
typedef struct KomModuleApi {
    uint32_t abi_version;
    uint32_t struct_size;

    /* 模块信息，可在创建任何实例之前调用：
     * {"vendor":"...","version":"2.1.0",
     *  "models":[{"type":"Heater","name":"...","description":"...","category":"...",
     *             "editor":{"command":"editors/HeaterEditor.exe","protocol":1}}]}
     * editor 可省略；省略时平台用通用表单。返回的字符串永久有效。 */
    const char* (*moduleInfo)(const char* language);

    KomStatus (*createModel)(const char* type, const char* language, KomHost* host,
                             const KomHostApi* host_api, KomModel** out);
    void (*destroyModel)(KomModel* model);

    /* 只读：对一份（可能不完整的）配置给出结果 JSON，不改变实例。
     * 界面编辑过程中反复调用它来刷新表单、校验输入。内部错误时返回 NULL。 */
    const char* (*describe)(KomModel* model, const char* config_json);

    /* 原子地应用配置：成功则实例进入"已配置"，result_json 同 describe；
     * 失败返回 KOM_ERR_INVALID_CONFIG，实例保持原来的配置不变。 */
    KomStatus (*configure)(KomModel* model, const char* config_json, const char** result_json);

    /* 按当前配置生成方程组快照。未配置时返回 KOM_ERR_NOT_CONFIGURED。 */
    KomStatus (*buildProblem)(KomModel* model, const KomProblemApi** api, KomProblem** out);
} KomModuleApi;

/* 模块唯一的导出符号。host_abi_version 为平台编译时的 KOM_ABI_VERSION；
 * 大版本不一致时返回 NULL。 */
typedef const KomModuleApi* (*KomGetModuleFn)(uint32_t host_abi_version);

#define KOM_ENTRY_SYMBOL "komGetModule"

#ifdef __cplusplus
}
#endif

#endif /* KOM_MODEL_H */
