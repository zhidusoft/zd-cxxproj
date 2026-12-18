# KOM 模型接口规范 1.0-rc1（ABI 0.1）

- **状态**：rc1。热力学一节（KomThermoApi）待张舵确认，结构可能在 1.0 前改，见第 11 节；其余各节按定稿写。
  rc 期间各版本之间不兼容，平台只加载与自己版本完全一致的模块（第 2 节）。
- **与头文件的关系**：类型、函数签名和结构布局以 `kom_model.h` 为准；语义和约定以本文为准。
  头文件的注释只留要点，两者说法有出入时按本文改头文件。
- **同目录的文件**：
  - `kom_model.h`：C ABI，C99 起可用，按 C11 和 C++17 验证；
  - `kom_cbor.h`：结构化数据的 CBOR 编解码，只有头文件，C11 / C++17；
  - `README.md`：本文。
- **相关的程序**在 kRto 仓库的 `sdk/kom/`：一致性检查 komcheck、测试用热力学 testthermo、示例模型 heater、
  示例宿主 host_demo。见第 12 节。
- **用语**：
  - "必须""不得"是要求，违反就是错；"应"是建议。
  - "平台"指加载模型模块的一方（kRto 后端、komcheck、host_demo 都是）；"模型"指模型模块和它创建的对象。
  - 括号里的 D94、D95、D96、N1 等是项目决议和调查的编号，只供追溯，不影响条文的含义。

---

## 1. 范围

- 一个**模型模块**是一个动态库，只导出一个符号 `komGetModule`，返回函数表 `KomModuleApi`。
- 平台只认这一种接口。C++ 内置模型、Python/pyomo 模型、CAPE-OPEN 单元、旧的二进制模型都通过
  "实现本接口的适配模块"接入。
- 本规范包括：
  - 四张函数表：模块（KomModuleApi）、方程组（KomProblemApi）、宿主服务（KomHostApi）、热力学（KomThermoApi）；
  - 结构化数据的 CBOR 约定和 JSON 视图；
  - 配置文档、describe 结果、moduleInfo、estimate 设置、报表的内容；
  - 变量、方程、端口的描述和名称语法。
- 本规范不包括：求解器；流程层（流股连接、全流程自由度、目标函数）；工程文件格式；平台侧热力学服务的实现；
  C++ SDK。SDK 只有头文件（D94/9）：现在是 `kom_cbor.h`，C++ 封装以后加在它上面。

---

## 2. ABI 与版本

### 2.1 入口

```c
typedef const KomModuleApi* (*KomGetModuleFn)(uint32_t host_abi_version);
#define KOM_ENTRY_SYMBOL "komGetModule"
```

- 模块必须导出 `komGetModule`，不得导出别的符号（Windows 用 `dumpbin /exports`、Linux 用
  `nm -D --defined-only` 核对）。导出写法用头文件里的 `KOM_EXPORT`。
- 导出名是不带 C++ 名字修饰的 `komGetModule`。`kom_model.h` 在 `extern "C"` 里声明了它，C 和 C++ 写的模块
  都只要包含 `kom_model.h`、用 `KOM_EXPORT` 定义入口，C++ 不用另写 `extern "C"`：

```cpp
#include "kom/kom_model.h"

KOM_EXPORT const KomModuleApi* komGetModule(uint32_t host_abi_version) {
    /* 按下面的规则决定接不接受，接受时返回模块的函数表 */
}
```

  宿主不定义 `komGetModule`，这个声明对宿主没有作用；不要它时在包含前定义 `KOM_NO_ENTRY_DECLARATION`。
- `host_abi_version` 是平台编译时的 `KOM_ABI_VERSION`，即 `(KOM_ABI_MAJOR << 16) | KOM_ABI_MINOR`。
- 模块按下面的规则决定接不接受，不接受就返回 NULL：
  - 大版本不同：不接受；
  - 大版本为 0（rc 期间）：小版本也必须与模块编译时的完全一致；
  - 1.0 以后：大版本相同即接受。
- 接受时返回的函数表在模块卸载前有效。`komGetModule` 可以调用多次，不得有副作用。
- 平台核对返回的表：`abi_version` 合乎上面的规则，`struct_size` 不小于平台要读的字段的末端。

### 2.2 版本号

| 阶段 | KOM_ABI_MAJOR | KOM_ABI_MINOR | 兼容规则 |
|---|---|---|---|
| rc（现在） | 0 | rc 的序号（1.0-rc1 是 0.1） | 小版本也必须完全一致。rc 之间可能不兼容，例如热力学结构改了 |
| 定稿 | 1 | 0 起 | 大版本相同即兼容；小版本只在表尾追加 |

rc 期间编出来的模块会被 1.0 的平台干净地拒绝，不会在结构变了以后静默错位。

### 2.3 扩展规则

- 每张函数表以 `abi_version`、`struct_size` 开头。小版本只在**表尾**追加函数指针。读的一方先看
  `struct_size` 盖不盖得住某个字段，再读它。
- 描述结构（KomVariable、KomConstraint、KomPortMap、KomErrorInfo、KomLogRecord）的布局在大版本内不变；
  1.0 以后不能再加字段，要加只能升大版本。KomFlashResult 同样，但它还在待定（第 11 节 M7）。
- CBOR 文档里新增键不破坏兼容：读的一方必须忽略不认识的键。删键、改键的类型或含义要升大版本。
- 函数指针的必备与可选：

| 表 | 必备（不得为 NULL） | 可选 |
|---|---|---|
| KomModuleApi | 全部 7 个：moduleInfo、createModel、destroyModel、describe、configure、buildProblem、modelLastError | 无 |
| KomProblemApi | destroy、variables、constraints、ports、jacobianStructure、setX、evalConstraints、evalJacobian、estimate、lastError | 目标函数三个（objectiveGradientStructure、evalObjective、evalObjectiveGradient）成组出现，要么都有，要么都是 NULL；Hessian 两个（hessianStructure、evalHessian）同样成组；report 单独可选 |
| KomHostApi | 全部 4 个（平台提供）：log、isCancelled、acquireThermo、releaseThermo | 无 |
| KomThermoApi | 全部 5 个（平台提供）：componentCount、describe、phaseProperties、lnFugacityCoefficients、flash | 无 |

### 2.4 目标平台、对齐和调用约定

- ABI 只为 64 位目标定义：Windows x64、Linux x86_64、Linux aarch64。32 位目标不支持，`kom_model.h` 在
  `sizeof(void*) != 8` 时编译失败。（拟定，评审时可改。）
- 结构按平台默认的自然对齐，即编译器不加打包选项时的布局。`kom_model.h` 用 `#pragma pack(push, 8)`、
  `#pragma pack(pop)` 包住全部结构，包含它之前生效的 `#pragma pack` 或 `/Zp` 不改变它的布局。
- 入口和全部函数指针按平台默认的 C 调用约定（Windows x64 调用约定、System V AMD64、AAPCS64）。
  模块和宿主都不得用改默认调用约定的编译选项（例如 MSVC 的 `/Gv`）。
- `kom_model.h` 末尾用静态断言核对各结构的大小和关键字段的偏移，布局不对时编译就失败。大小如下（字节）：

| 结构 | 大小 | 结构 | 大小 |
|---|---|---|---|
| KomErrorInfo | 40 | KomPortMap | 24 |
| KomLogRecord | 40 | KomThermoApi | 48 |
| KomFlashResult | 48 | KomHostApi | 40 |
| KomVariable | 72 | KomProblemApi | 136 |
| KomConstraint | 72 | KomModuleApi | 64 |

---

## 3. 三个对象与生命周期

| 对象 | 谁创建 | 是什么 |
|---|---|---|
| KomModel | `createModel(type, language, host, host_api)` | 单元实例。它的全部输入是一份配置文档，没有其它隐藏状态 |
| KomProblem | `buildProblem(model)` | 按当前配置生成的方程组快照，承担求解期的全部计算：残差、雅可比、生成初值、报表 |
| KomHost | 平台 | 平台提供给模型的服务：日志、取消、热力学。每个单元一个 |

- **状态**：KomModel 只有两个状态，未配置和已配置。`configure` 成功一次就进入已配置；之后任何改动都是再调一次
  `configure`，平台始终持有完整的配置文档。
- **describe 只读**：对一份配置（可以不完整）回答"合不合法、表单是什么、端口是什么、有哪些初值方法"，
  不改变实例。界面编辑过程中反复调用它。
- **configure 原子**：要么整体接受，要么整体拒绝；拒绝时实例保持原来的配置（未配置的仍是未配置）。
- **方程组独立于模型**：problem 生成后与模型无关。模型重新配置、甚至销毁，已有的 problem 照样可用，
  结构和计算结果不变。所以 problem 不得引用模型里会变的状态。
- **宿主活得最长**：一个 KomHost 和它的 KomHostApi 表的生命周期覆盖它名下所有的 KomModel 和 KomProblem（4.1）。
- **销毁**：`destroyModel`、`KomProblemApi.destroy` 各销毁自己的对象，顺序任意。对象销毁前，它取得的
  热力学句柄必须都已归还（第 11.3 节）。
- **语言**：`createModel` 时给定，换语言就重建实例（实例很轻）。语言写成 `"en"`、`"zh"` 这类标签；
  模型不支持的语言不算错，用模型自己的缺省语言。所有给人看的文字（description、label、message）按这个语言。

---

## 4. 调用约定

### 4.1 指针、所有权和有效期

- 字符串一律 UTF-8、以 NUL 结尾。下标一律从 0 开始。
- 结构化数据一律是 CBOR 字节串（第 5 节）。输入写成 `(const uint8_t* data, size_t size)`；输出写成两个出参
  `(const uint8_t** data, size_t* size)`，函数返回 KomStatus。
- 平台传给模型的输入（字符串、CBOR、x、known、KomLogRecord 等）只在本次调用期间有效；模型要保留就自己复制。
  例外是宿主和热力学的句柄、函数表，模型可以保存下来接着用：
  - `KomHost*`、`KomHostApi*`（`createModel` 传入）有效到用它创建的全部 KomModel 和它们建出的全部 KomProblem 都销毁；
  - `KomThermo*`、`KomThermoApi*`（`acquireThermo` 给出）有效到对应的 `releaseThermo`（11.1）。
- 模型返回的函数表：
  - `komGetModule` 返回的 `KomModuleApi*` 有效到模块卸载（2.1）；
  - `buildProblem` 给出的 `KomProblemApi*` 有效到对应的 problem 销毁。
- 模型返回的其它指针由返回它的对象持有，平台不释放：

| 数据 | 有效到 |
|---|---|
| KomModel 返回的数据（describe、configure 的结果） | 同一实例的下一次调用或销毁 |
| KomProblem 的描述数组（variables、constraints、ports、jacobianStructure 等） | problem 销毁（problem 不可变） |
| `report`、`lastError` 返回的数据 | 同一 problem 的下一次调用或销毁 |
| `modelLastError` 返回的数据 | 同一实例的下一次调用或销毁 |
| `moduleInfo` 的数据 | 模块卸载 |
| 热力学 `describe` 的数据 | 该热力学句柄归还 |
| `log` 的 KomLogRecord（平台收到的） | 本次 `log` 调用结束，平台要保留就复制 |

- 交给对方写的缓冲区由调用方分配，大小按结构或参数给出的个数，被调用的一方不得写出界：
  - 平台调模型时（残差、雅可比值、x、known 等）由平台分配；
  - 模型调热力学服务时（性质、逸度系数，闪蒸结果 KomFlashResult 和它的组成、灵敏度数组）由调用的模型分配（11.3）。
- 任何异常（C++ 异常、Python 异常）都不得穿过本接口，必须转成状态码。
- 模型不应往 stdout、stderr 写东西，诊断信息走 `log`。平台可以把模型的 stdout 改指到别处或丢掉。

### 4.2 状态码

返回 KomStatus 的函数：0 成功，负数失败。正数不是合法的返回值，平台按模型错误处理。

| 码 | 值 | 含义 | 平台的处理 |
|---|---|---|---|
| `KOM_OK` | 0 | 成功 | |
| `KOM_ERR_INVALID_ARGUMENT` | −1 | 调用方传错了：空指针、长度不符、CBOR 不合约定、报表名没有声明 | 按调用方的错误报告 |
| `KOM_ERR_INVALID_CONFIG` | −2 | 配置被拒绝，原因在结果的 errors 里 | 只有 `configure` 返回它，并且照样给出结果 |
| `KOM_ERR_NOT_CONFIGURED` | −3 | 还没有成功 `configure` 过 | |
| `KOM_ERR_EVALUATION` | −4 | 当前点无法计算（越出定义域） | 求解器回退步长再试 |
| `KOM_ERR_THERMO` | −5 | 热力学计算失败（引擎故障，不是越出定义域） | |
| `KOM_ERR_UNSUPPORTED` | −6 | 可选的功能没有实现，例如没有初值方法 | 按各功能的回退做法，见 9.6 |
| `KOM_ERR_CANCELLED` | −7 | 宿主请求了取消 | |
| `KOM_ERR_INTERNAL` | −100 | 模型内部错误 | |

- 其它负数按 `KOM_ERR_INTERNAL` 处理。
- 失败时，平台不使用输出参数和输出缓冲区的内容。例外：`configure` 返回 `KOM_ERR_INVALID_CONFIG` 时照样给出结果；
  estimate 不论返回什么，平台都核对 known 的位置（9.6）。
- 失败的详情（短码、说明、涉及的方程、变量、热力学槽）由 `lastError` / `modelLastError` 给出（4.6）。

### 4.3 线程与全局状态（D94/6）

- 同一个 KomModel、同一个 KomProblem，同一时刻只被一个线程调用。平台可以并发调用不同的对象，
  包括同一模型建出的几个 problem 和模型本身。
- 模块不得持有跨实例共享的可变状态：没有全局变量、静态缓存、进程级的单例。进程级的资源（热力学引擎、
  许可证）只经平台的服务访问。
- 初始化一次、之后只读的数据（例如 moduleInfo 的缓冲区、常数表）可以放在模块级，初始化必须线程安全
  （例如 C11 的 `call_once`）。
- 宿主服务（log、isCancelled、acquireThermo、releaseThermo）只在平台调进模型的那次调用里、在同一个线程上调用。
  模型内部自己开线程时，由调用线程代为调宿主服务。（拟定，评审时可改。）

### 4.4 确定性

- 同一份配置（规范形 CBOR）、同一输入，全部输出逐位相同，包括 x、残差、雅可比、估值、报表、describe 的结果。
  CBOR 输出按规范形比较：键序这类写法上的差别由平台规范化消除，内容不得有差别。
- 不得依赖时间、线程数、对象地址，或配置以外的随机种子。
- 浮点环境（舍入模式、次正规数的处理）由平台保证一致；模型不得改动它，改了必须在返回前恢复。

### 4.5 取消（D95/E）

- KOM 1.0 没有求解服务。模型自带的求解（例如精馏初值里的 IPOPT）在模型内部完成。
- 长时间的计算（生成初值、模型内部的求解）应定期调 `isCancelled`；返回非 0 表示用户要求取消，模型应尽快
  返回 `KOM_ERR_CANCELLED`。
- 取消以后对象仍然可用：problem 照常可以调用，模型的配置不变。

### 4.6 错误详情：lastError 与 modelLastError

```c
typedef struct KomErrorInfo {
    KomStatus status;    /* 与那次调用的返回值相同 */
    const char* code;    /* 机器可读的短码；没有时为 "" */
    const char* message; /* 说明，按创建时的语言 */
    int32_t constraint;  /* 方程下标，-1 表示无 */
    int32_t variable;    /* 变量下标，-1 表示无 */
    int32_t slate;       /* 热力学槽下标，-1 表示无 */
} KomErrorInfo;
KomStatus (*lastError)(KomProblem* problem, const KomErrorInfo** out);    /* KomProblemApi，必备 */
KomStatus (*modelLastError)(KomModel* model, const KomErrorInfo** out);   /* KomModuleApi，必备 */
```

- 给出该对象**最近一次失败调用**的详情。成功的调用不清除它。
- 从没失败过时：status 为 `KOM_OK`，code、message 为 `""`，三个下标为 −1。
- `lastError` 覆盖 problem 上所有返回 KomStatus 的调用；`modelLastError` 覆盖模型上的 describe（内部错误）、
  configure（包括 `KOM_ERR_INVALID_CONFIG`）和 buildProblem（例如热力学槽的组分数不符）。
- 平台在失败的调用之后、对同一对象的下一次调用之前取详情。这两个函数本身返回 `KOM_OK`，只在参数不对时返回负数。
- code 应是小写的 ASCII 短词，如 `"thermo"`、`"domain"`、`"singular"`、`"config"`、`"settings"`，
  同一种原因始终用同一个 code，便于平台和 AI 分类。下标要在范围内。

### 4.7 结构化日志

```c
typedef struct KomLogRecord {
    int32_t level;       /* KOM_LOG_DEBUG 1 / INFO 2 / WARN 3 / ERROR 4，与 ZLOG_LEVEL 一致 */
    KomStatus status;    /* 相关的状态码，没有时为 KOM_OK */
    const char* code;    /* 同 KomErrorInfo.code；没有时为 "" */
    const char* message; /* 按创建时的语言 */
    int32_t constraint, variable, slate;  /* -1 表示无 */
} KomLogRecord;
void (*log)(KomHost* host, const KomLogRecord* record);
```

- 模型经 `log` 写诊断信息，代替自己写 stdout、stderr。
- 平台给每条记录附上单元、模型类型和模块版本，以 JSON Lines 输出。
- 例如模型升级了旧版本的配置时，应写一条 INFO（heater 的 code 是 `"upgrade"`）。

---

## 5. 数据：CBOR 约定（D96）

### 5.1 哪些数据是 CBOR

配置文档；describe、configure 的结果；moduleInfo；estimate 的设置；报表；热力学的 describe。
按两种规则校验：

| 规则 | 用于 | NaN、±Inf |
|---|---|---|
| 配置 | 配置文档；estimate 的设置；describe、configure 结果里的 `config` 段 | 禁止，缺值用 null |
| 结果 | 其它所有输出 | 允许 |

### 5.2 编码约定

| 项 | 约定 |
|---|---|
| 编码 | RFC 8949 §4.2.1 核心确定性编码：整数头和长度头取最短；浮点取保值的最短宽度（f16、f32、f64）；不用不定长；映射键按编码后的字节序排序。不用 dCBOR 一类更严的规范 |
| 谁保证 | 平台收到模型的数据后统一规范化：写法不规范的改写成规范形，不拒收；不合本表其余各条的拒收，视为模型错误。平台交给模型的数据都是规范形。模型可以不写规范形（`komCborWriterCanonicalize` 能做） |
| 一份数据 | 恰好一个数据项，后面不得有多余的字节 |
| 映射键 | 只许文本串；同一映射里不许重复 |
| 整数 | 只许 int64 范围。超出的（含 bignum，tag 2、3）拒收 |
| int 与 double | 是不同的值，不互换。写的一方按字段类型写：schema 的 `int` 写整数，`number` 写浮点（整数值的 350.0 也写成浮点）。读的一方可以宽容，但写的一方不得依赖对方宽容 |
| −0.0 | 规范化为 0.0 |
| NaN | 只在结果里允许，统一写成 `f97e00`，不保留载荷和符号。±Inf 写成 `f97c00`、`f9fc00` |
| 简单值 | 只许 false、true、null。undefined 和其它简单值拒收 |
| 标签 | 只许 tag 86 和 tag 40，其它一律拒收 |
| tag 86 | RFC 8746 的 float64 小端类型化数组：内容是字节串，长度是 8 的倍数（可以是 0）。内容原样保留：−0.0、NaN 的载荷、±Inf 都不改，配置里也允许。读的一方用 memcpy 取值（字节串在缓冲区里不一定对齐） |
| tag 40 | 行优先二维矩阵：`40([[行, 列], 86(...)])`。行、列都是大于 0 的整数，元素必须是 tag 86，个数等于行 × 列。0 行或 0 列的空矩阵写不带标签的空数组 `[]`。不用列优先的 tag 1040 |
| 文本 | 合法的 UTF-8 |
| 嵌套 | 数组、映射最多 64 层（tag 86、tag 40 不算层）。这是 `kom_cbor.h` 的上限 |

`kom_cbor.h` 实现了上表：写入（KomCborWriter）、规范化与校验（`komCborCanonicalize`、`komCborValidate`、
`komCborIsCanonical`）、读取（KomCborCursor）和 JSON 视图（`komCborToJson`）。错误码和用法见它的注释。
它的每一块分配不超过 `KOM_CBOR_SIZE_MAX`（默认 `SIZE_MAX`，可以在包含前改小），乘法先查溢出；写入函数的输入
可以落在同一个写入端自己的缓冲区里。

### 5.3 JSON 视图

给人看、给 AI 看、写日志和报告时，把 CBOR 转成 JSON：

| CBOR | JSON |
|---|---|
| 整数 | 数；绝对值超过 2^53−1 时写成十进制字符串 |
| 浮点 | 数，取能原样读回的最短写法（定点和科学记数里较短的那种），整数值不带小数点（350.0 写成 `350`）。NaN、+Inf、−Inf 写成字符串 `"NaN"`、`"Infinity"`、`"-Infinity"` |
| 文本 | 字符串 |
| 字节串 | base64url 字符串，不带填充 |
| tag 86 | 数的数组 |
| tag 40 | 按行的嵌套数组，如 `[[1, 2, 3], [4, 5, 6]]` |
| 数组、映射、false、true、null | 原样 |

JSON 分不清整数和浮点、字节串和文本、普通数组和 tag 86。所以 **JSON 转回 CBOR 必须按字段类型**（7.2 的类型表）：

- 先拿去掉 `parameters` 的配置调一次 describe，从结果的 schema 和 estimate 一节读出各字段的类型；
- 再按类型转：`int` 必须是整数且在 int64 内（`1.5` 是错）；`number` 写成浮点；`bytes` 按 base64url 解码；
  `vector` 写成 tag 86；`matrix` 写成 tag 40（各行长度必须相同）；`array` 按 `items` 的类型逐个转；
- schema 没有声明的键，按字面转：没有小数点和指数的数写整数，其余写浮点；
- 配置文档的 `version` 总是整数；estimate 设置里 `specs` 的值总是浮点。

komcheck 读 JSON 用例时就是这样转的，平台以后也这样做。

---

## 6. 配置文档

```
{
  "version": 2,
  "parameters": {"Specification": "Duty", "FeedStage": [10, 20]},
  "slates": [{"id": "Main", "package": "PR", "components": ["C1", "C2"]}],
  "private": { ...模型私有... }
}
```

### 6.1 各段的归属

| 段 | 谁定义 | 谁写 | 说明 |
|---|---|---|---|
| `version` | 模型 | 模型（升级时） | 整数，≥ 1，缺省视为 1 |
| `parameters` | 模型（schema） | 界面按 schema 填；模型规范化、补默认值 | 键是 schema 里字段的 name |
| `slates` | 平台 | 平台按单元绑定的热力学槽填写；模型和界面只读 | 每个元素 `{"id", "package", "components"}`，components 是组分别名的数组。`acquireThermo` 的 `slate_index` 就是这个数组的下标 |
| `private` | 模型 | 模型和它的定制编辑器 | 平台原样保存，不解释 |

- 顶层目前只有这四个键。平台以后加键时，模型必须忽略不认识的键（2.3）。
- 配置按"配置"的规则校验：不许 NaN 和 ±Inf。

### 6.2 版本与升级（D94/5）

- `version` 是模型定义的整数。moduleInfo 里每个模型声明当前的 `config_version`。
- 收到旧版本时模型负责升级。describe 和 configure 的结果里，`config` 段给出升级后的 `version`、`parameters`；
  `private` 要改时一并给出，省略表示不变；`slates` 不归模型，不在结果里，平台原样保留。
- configure 成功后，平台用结果的 `config` 替换自己保存的那几段。describe 也给出升级后的 `config`，但不改变实例，
  平台也不替换保存的那份。
- 收到比自己新的版本时拒绝：describe 给出 `ok: false`，configure 返回 `KOM_ERR_INVALID_CONFIG`，
  errors 里有一条 path 为 `"version"` 的。

**相对草案 v1 的改变**：草案 v1（kRto 37cd37e 的 `docs/model-abi/kom_model.h:296-297`）规定结果的 `config`
只回 `parameters`，`private` 由平台原样保留、不归模型规范化。现在 `private` 也可以由模型在结果里改写：
模型负责升级配置，`private` 的内容也可能要升级。

---

## 7. describe 与 configure 的结果

```c
KomStatus (*describe)(KomModel* model, const uint8_t* config, size_t config_size,
                      const uint8_t** result, size_t* result_size);
KomStatus (*configure)(KomModel* model, const uint8_t* config, size_t config_size,
                       const uint8_t** result, size_t* result_size);
```

- describe：配置不合法不算调用失败，返回 `KOM_OK`，结果的 `ok` 为 false。只有内部错误才返回负数，详情见
  `modelLastError`。
- configure：成功时进入已配置，结果同 describe。配置不合法时返回 `KOM_ERR_INVALID_CONFIG`，结果照样给出、
  errors 写明原因，实例保持原来的配置。
- 两者对同一份配置给出的结果相同（configure 成功时）。

### 7.1 结果的各项

```
{
  "ok": true,
  "errors": [{"path": "parameters.FeedStage[1]", "message": "..."}],
  "config": {"version": 2, "parameters": {...}, "private": {...}},
  "schema": [ ...字段... ],
  "topology": {"ports": [{"name": "Feed", "direction": "in", "slate": 0}, ...], "slates": 1},
  "estimate": {"methods": [ ... ]},
  "reports": [{"name": "Profile", "title": "...", "display": "table"}]
}
```

| 键 | 内容 |
|---|---|
| `ok` | bool。false 时 errors 至少有一条 |
| `errors` | 数组，每条 `{"path", "message"}`。path 指向出错的位置，写法同名称语法（第 9.3 节）：`parameters.FeedStage[1]`、`slates[0].components`、`version`；`""` 表示整份配置。message 按创建时的语言 |
| `config` | 升级、补全默认值以后的配置（第 6 节），按"配置"的规则校验。ok 为 false 时可以省略 |
| `schema` | 本配置下的参数表单，已按当前取值算好（见 7.2）。ok 为 false 时也应尽量给出，界面要靠它显示表单和错误 |
| `topology` | 端口和热力学槽数（第 10 节） |
| `estimate` | estimate 的设置表单（7.4） |
| `reports` | 可用的报表（7.5）。没有就省略或写空数组 |

### 7.2 schema 的字段

每个字段是一个映射：

| 键 | 必有 | 内容 |
|---|---|---|
| `name` | 是 | 参数名，即 `parameters` 里的键 |
| `type` | 是 | 见下表 |
| `label` | | 界面上的名称，按创建时的语言 |
| `description` | | 说明 |
| `default` | | 默认值，类型同字段 |
| `affects` | | `"topology"` 或 `"problem"`，省略时为 `"problem"`（7.3） |
| `group` | | 界面上的分组名 |
| `visible` | | bool，省略时为 true。按当前取值算好，例如某个模式下才显示的字段 |
| `options` | enum 必有 | `[{"value", "label"}]` |
| `items` | array 必有 | 元素的类型，写法同字段（只用 type 和约束类的键） |
| `length` | | array 的固定长度；省略表示长度可变 |
| `dimension`、`unit` | | number 的量纲和单位，取自平台的量纲表、单位表；无量纲为 `""` |
| `min`、`max` | | int、number 的上下限 |

| type | CBOR | JSON 视图 |
|---|---|---|
| `bool` | false / true | false / true |
| `int` | 整数（int64） | 数，超过 2^53−1 写字符串 |
| `number` | 浮点（double） | 数 |
| `string` | 文本 | 字符串 |
| `enum` | 文本，取 options 里的某个 value | 字符串 |
| `array` | 数组，元素按 `items` | 数组 |
| `bytes` | 字节串 | base64url 字符串 |
| `vector` | tag 86 | 数的数组 |
| `matrix` | tag 40，空矩阵写 `[]` | 按行的嵌套数组 |

### 7.3 affects（D94/3）

- `"topology"` 只用于会改变**端口数或热力学槽数**的参数。平台改了这类参数，可能要重新连流股、绑热力学槽。
- 其余只改方程的参数一律是 `"problem"`。改了它们，平台重建方程组即可。

### 7.4 estimate 的设置表单

```
"estimate": {
  "methods": [{"name": "default", "label": "...",
               "options": [ ...字段，写法同 schema... ],
               "specs": [{"name": "Duty", "dimension": "power", "unit": "kJ/h",
                          "variable": "Q", "default": 0.0}]}]
}
```

- `methods`：可选的初值方法。没有初值方法的模型给空数组或省略 `estimate`，`estimate()` 返回
  `KOM_ERR_UNSUPPORTED`（9.6）。
- `options`：该方法的选项，字段写法同 schema。
- `specs`：工艺规格。值一律是 double。`variable` 是对应的变量名，可以省略。
- **规格的填值（D94/2）**：规格声明了 `variable`、并且该变量在流程里已被固定时，平台用固定值填这个规格。
  界面上怎样提示、能不能手填覆盖，是平台的事。

estimate 的设置（CBOR，按"配置"的规则）：

```
{"method": "default", "options": {"Tol": 1e-6}, "specs": {"Duty": 1500.0}}
```

### 7.5 报表

- `reports` 里每项 `{"name", "title", "display"}`；display 目前只用 `"table"`。
- `report(problem, name, x, &data, &size)` 在点 x 处计算名为 name 的报表，name 必须是声明过的，否则返回
  `KOM_ERR_INVALID_ARGUMENT`。输出（按"结果"的规则）：

```
{"columns": [{"name": "T", "unit": "K"}, ...], "rows": [[300.0, ...], ...]}
```

  数值是 double。

---

## 8. moduleInfo、定制编辑器和模型包

```c
KomStatus (*moduleInfo)(const char* language, const uint8_t** data, size_t* size);
```

- 可以在创建任何实例之前调用。数据在模块卸载前有效，按"结果"的规则校验。

```
{"vendor": "...", "version": "2.1.0",
 "models": [{"type": "Heater", "name": "...", "description": "...", "category": "...",
             "config_version": 2,
             "icon": h'<svg ...>...</svg>',
             "ports": [{"name": "Feed", "x": 0.0, "y": 0.5}, ...],
             "doc": "docs/Heater.md",
             "editor": {"command": "editors/HeaterEditor.exe", "protocol": 1}}]}
```

| 键 | 内容 |
|---|---|
| `vendor`、`version` | 模块的厂商和版本（文本） |
| `models[].type` | `createModel` 的 type |
| `models[].name`、`description`、`category` | 按 language 的显示名、说明和分类 |
| `models[].config_version` | 当前的配置版本（第 6.2 节） |
| `models[].icon` | 可省略。SVG 的 UTF-8 字节，CBOR 字节串（D95/D） |
| `models[].ports` | 可省略。端口在图标上的默认位置：`[{"name", "x", "y"}]`，x、y 相对图标外框归一化，范围 [0, 1]，原点在左上角（与 SVG 一致）。topology 里有、这里没列的端口（例如端口数由参数决定的进料），由平台按方向排在左边或右边。界面可以覆盖 |
| `models[].doc` | 可省略。包内说明文档（Markdown）的相对路径 |
| `models[].editor` | 可省略，省略时平台用通用表单 |

- **定制编辑器（D94/7）**：第一期是独立程序，`command` 是它在包内的相对路径，与平台经标准输入输出交换 JSON
  （配置按第 5.3 节转成 JSON 视图，回来时按字段类型转回）。消息格式由 `protocol` 标明版本，协议另定（W60）。
  编辑器可以写 `private` 段。
- **模型包（D94/8）**：一个模型包 = 模型模块（DLL / so）+ 可选的定制编辑器 + 说明文档。`doc`、
  `editor.command` 是相对于模型包根目录的路径。包的目录布局随定制编辑器的协议一起定。

---

## 9. 变量与方程

### 9.1 变量

```c
typedef struct KomVariable {
    const char* name;        /* 名称语法（9.3），实例内唯一 */
    const char* description; /* 按创建时的语言 */
    const char* dimension;   /* 量纲，取自平台量纲表；无量纲为 "" */
    const char* unit;        /* 单位，取自平台单位表；无量纲为 "" */
    double lower, upper;
    double initial;          /* 模型给的默认初值 */
    double nominal;          /* 典型量级，供求解器缩放；0 表示不知道 */
    uint32_t flags;          /* KOM_VAR_FIXABLE | KOM_VAR_DEFAULT_FIXED */
} KomVariable;
```

- 字符串都不得为 NULL。`lower ≤ upper`。
- `KOM_VAR_FIXABLE`：在"可固定变量"页列出，供用户勾选。
- `KOM_VAR_DEFAULT_FIXED`：模型推荐的默认规格，`initial` 就是默认的固定值。
- 变量全集就是方程组的变量，固定哪些由平台决定。

### 9.2 方程

```c
typedef struct KomConstraint {
    const char* name;        /* 名称语法（9.3），实例内唯一 */
    const char* description; /* 按创建时的语言 */
    const char* dimension;   /* 残差的量纲；无量纲为 "" */
    const char* unit;        /* 残差的单位；无量纲为 "" */
    double lower, upper;     /* 等式约束 lower == upper == 0 */
    double nominal;          /* 残差的典型量级，供缩放和诊断；0 表示不知道 */
    uint32_t flags;          /* KOM_CON_LINEAR */
    const char* formula;     /* 可读的方程式，只供显示和诊断，平台不解析；可以为 NULL */
} KomConstraint;
```

- name、description、dimension、unit 不得为 NULL；formula 可以为 NULL。
- `KOM_CON_LINEAR`：线性约束，雅可比为常数，Hessian 的贡献为 0。
- `nominal` 与 KomVariable 的同义。

### 9.3 名称语法（N4）

变量名、方程名在实例内唯一，变量和方程各自一个命名空间（CU 表达式、固定值、流股连接按名字引用）：

```
名字   = 段 ( "." 段 )*
段     = 标识符 [ "[" 下标 ( "," 下标 )* "]" ]
标识符 = [A-Za-z_][A-Za-z0-9_]*
下标   = 整数 | 标识符 | 引号串
整数   = [0-9]+
引号串 = "'" 字符* "'"          其中 \' 表示 '，\\ 表示 \
```

- 例子：`Stage[3].T`、`Feed.F[C1]`、`x[1,'a b']`。
- **规范形**：没有空白；整数不带前导零；下标只有在不是标识符、也不是规范的整数时才加引号。
  名称一律写规范形。
- **适配层的映射**：原名已经合语法、是规范形的（pyomo 的 `fi[C1]`、`x[1,2]`），原样使用；否则按上面的规则
  给下标加引号、去掉空白。映射必须确定、可逆：旧工程里的 CU 表达式、固定值和流股连接由离线转换工具据此改写
  （D95/G）。段名本身不合语法的原名怎样映射，由各适配层落实，同样要求确定、可逆。
- 端口名用作变量名的第一段（如 `Feed.T`），所以应是标识符。

### 9.4 方程组的结构

- `variables`、`constraints`、`ports` 返回个数（≥ 0）和数组，数组由 problem 持有，problem 销毁前不变。
- `jacobianStructure` 返回约束雅可比的非零元个数和 COO 的行、列数组：行是方程下标，列是变量下标，都在范围内。
  结构之外的导数必须为 0。
- 平台按结构分配 `evalJacobian` 的输出：值的顺序与结构相同。

### 9.5 计算

- 先 `setX(x)`，再任意次 `evalConstraints`、`evalJacobian`；模型可以在两次 setX 之间缓存（例如热力学结果）。
  没有成功的 setX 之前不得调 eval。
- 当前点算不了（越出定义域）返回 `KOM_ERR_EVALUATION`，求解器回退步长。
- 目标函数三个指针是可选的：单元模型一般没有目标，目标由平台在流程层定义。
- Hessian 两个指针是可选的，第一期平台不调用（D94/10），模型可以填 NULL。提供时：
  L = obj_factor·f(x) + Σ λ_i·c_i(x)，只填下三角（row ≥ col）。

### 9.6 生成初值：estimate

```c
KomStatus (*estimate)(KomProblem* problem, const uint8_t* settings, size_t settings_size,
                      const uint8_t* known, double* x);
```

- settings 按 7.4 的表单填写，按"配置"的规则校验。
- `known[i] != 0`：`x[i]` 是给定值（已固定的变量、上游流股、用户锁定的初值），模型必须原样保留，
  **不论返回什么**。平台会核对，改动视为模型错误。
- `known[i] == 0`：`x[i]` 是起点，由模型改写。
- **没有初值方法（N2）**：返回 `KOM_ERR_UNSUPPORTED`。平台不用 x 的内容，改用"known 位置取给定值、
  其余取变量的 initial"作起点。桥接模块、CAPE-OPEN 适配、Source 这类给不出估值的模型就这样做。
- 其它负数：初值生成失败，平台不用 x 的内容，报告 `lastError` 的详情。
- 生成初值可能很久，模型应定期查 `isCancelled`（4.5）。

### 9.7 自由度

- 默认规格 = DEFAULT_FIXED 的变量 ∪ 进口端口的变量（由上游流股给值）。它们的个数必须等于 n − m
  （变量数减方程数），这样新拖入的单元默认就是方阵。两者重叠的变量只算一次。

---

## 10. 端口

```c
typedef struct KomPortMap {
    int32_t port;                   /* topology.ports 里的下标 */
    int32_t temperature;            /* 变量下标 */
    int32_t pressure;               /* 变量下标 */
    int32_t component_count;        /* = 所用热力学槽的组分数 */
    const int32_t* component_flows; /* 每个组分的摩尔流量变量下标 */
} KomPortMap;
```

- 端口本身由 describe 结果的 `topology.ports` 给出：`{"name", "direction": "in" | "out", "slate"}`，
  slate 是它用的热力学槽（`slates` 的下标）。`topology.slates` 是热力学槽数。
- KomPortMap 只给变量下标。`temperature`、`pressure` 和 `component_flows` 里的每一个都必须是有效的变量下标
  （N1：不允许 −1）。没有压力变量的外部单元（例如 OilProp 的入口），由桥接模块补一个压力变量，端口语义不变；
  这个变量怎样定（随上游流股，或固定值）由桥接模块按 9.7 的自由度约定处理。
- **单位固定（D94/1）**：温度 K，压力 kPa，组分流量 kmol/h。这是约定，不由模型声明，也不靠 T、P、
  fi_xx 这类命名识别。模型内部用别的单位时，自己在端口变量上换算。
- `component_count` 等于该端口所用热力学槽的组分数；组分顺序与配置里该槽的 components 相同。

---

## 11. 热力学（待张舵确认）

> **本节是 rc 状态。** 结构和函数在 1.0 前可能改（议题 4）。11.1–11.4 写的是 rc1 的现状；11.5 列出待定的事项和选项。
> 热力学改动只涉及 KomThermoApi、KomFlashResult 和平台、testthermo 的实现；模块表、方程组表、宿主表、CBOR、
> 名称、lastError、日志都不受影响。

### 11.1 取得与归还

```c
KomStatus (*acquireThermo)(KomHost* host, int32_t slate_index, const KomThermoApi** api, KomThermo** thermo);
void (*releaseThermo)(KomHost* host, KomThermo* thermo);
```

- `slate_index` 是配置文档 `slates` 的下标。同一热力学槽在平台内共享。
- 句柄可以由取它的 problem 或模型持有。取了必须还：持有它的 problem 和模型都销毁以后，句柄必须已经归还。
  句柄和函数表 `*api` 有效到这次归还，归还以后不得再用。
- 模型不得绕过平台直接调热力学引擎（议题 6，4.3）。

### 11.2 单位和导数

- T [K]，P [kPa]；组成 n 是各组分物质的量，任意正比例尺度，函数返回的是每 kmol 混合物的强度性质。
- 焓 [kJ/kmol]，熵和热容 [kJ/(kmol·K)]，摩尔体积 [m³/kmol]。
- 导数一律按行排列 `(d/dT, d/dP, d/dn_0, …, d/dn_{nc−1})`，每个性质占 2 + nc 个 double。对 n 的导数是在
  传入的 n 上、不先归一化地对 n_j 求（M1 待确认）。导数指针传 NULL 表示不要导数。

### 11.3 函数

| 函数 | 作用 |
|---|---|
| `componentCount(thermo)` | 组分数 |
| `describe(thermo, &data, &size)` | 组分元数据和能力，CBOR（结果规则），句柄归还前有效：`{"package", "components": [{"alias", "name", "cas", "mw", "tc", "pc", "omega"}], "properties": [...], "derivatives": [...], "flash": [...]}`。mw、tc、pc、omega 是 double，三个列表是整数（性质编号、闪蒸类型）。rc1 只把编码从 JSON 改成 CBOR，内容不变 |
| `phaseProperties(thermo, phase, T, P, n, nprops, prop_ids, values, d_values)` | 单相性质。values 有 nprops 个；d_values 为 nprops × (2+nc) 或 NULL。请求了导数而给不出时返回 `KOM_ERR_UNSUPPORTED` |
| `lnFugacityCoefficients(thermo, phase, T, P, n, ln_phi, d_ln_phi)` | ln 逸度系数。ln_phi 有 nc 个；d_ln_phi 为 nc × (2+nc) 或 NULL |
| `flash(thermo, flash_type, spec1, spec2, n, result)` | 闪蒸，n 是进料组成 |

- 相：`KOM_PHASE_VAPOR` 0，`KOM_PHASE_LIQUID` 1。
- 性质编号：焓 0、熵 1、摩尔体积 2、热容 3；黏度 4、导热系数 5、表面张力 6（传递性质，可能不提供导数，单位待定 M4）。
- 闪蒸类型：TP 0（spec1 = T，spec2 = P）、PH 1（P、H）、PVF 2（P、汽化率）、TVF 3（T、汽化率）。
- KomFlashResult：T、P、汽化率，液相、汽相组成（摩尔分率，各 nc 个）；可选的灵敏度是输出
  (T, P, vf, x[nc], y[nc]) 对输入 (spec1, spec2, n[nc]) 的导数，行优先 (3+2nc) × (2+nc)，传 NULL 表示不要。
- 输出都由调用的模型分配：phaseProperties 的 values、d_values，lnFugacityCoefficients 的 ln_phi、d_ln_phi，
  flash 的 KomFlashResult 结构本身和它的两个组成数组、灵敏度数组。热力学服务只往里写，不分配也不保留。

### 11.4 失败

- 失败必须返回负的状态码，不得返回 0 值冒充结果。越出定义域返回 `KOM_ERR_EVALUATION`（求解器回退步长），
  引擎故障返回 `KOM_ERR_THERMO`，不提供的性质、导数或闪蒸类型返回 `KOM_ERR_UNSUPPORTED`。要不要再细分见 M8。

### 11.5 待定事项（议题 4，与张舵一起确认）

| # | 事项 | 选项 | 影响 |
|---|---|---|---|
| M1 | 组成的定义域（以及 11.2 导数的含义） | (a) 允许有限的负值，只要求 Σn > 0；(b) 只允许非负 | 头文件一句话。(b) 牵连精馏改列式：精馏求解中会在 x_i ≥ −0.1 的点上求值 |
| M2 | 合并调用或缓存 | (a) 加一个合并调用，一次返回 lnφ 和指定的性质；(b) 契约要求平台按 (槽, 相, T, P, n) 缓存最近一次结果；(c) 交给适配层 | (a) 改接口；(b) 平台实现缓存并定义失效规则；(c) 每个模型各写一遍 |
| M3 | PS 闪蒸 | (a) 加 `KOM_FLASH_PS`；(b) pyomo 继续走 Python 侧的闪蒸；(c) 模型用 TP 闪蒸自己迭代 | (b) 的话 pyomo 的初值生成仍依赖进程级的热力学库，与 4.3 冲突 |
| M4 | 传递性质的单位和导数 | 定单位、表面张力取哪个相；导数必须给，或允许平台做差分 | 影响 TransportProperty 单元和平台的热力学服务 |
| M5 | 焓的参考态和理想气体部分 | 在 describe 里声明参考态；理想气体部分 (a) 加每个组分的理想气体焓和热容；(b) 加偏离焓；(c) 把 Cp 表算作槽的配置，平台直接给出换算好的 H | 影响精馏的等价性 |
| M6 | 热力学槽的身份 | 槽的配置包括 BIP、Cp 的覆盖并在 describe 里给出标识（例如哈希），只有设置完全相同的单元共用一个槽；或者不允许模型自带覆盖 | 影响配置文档 slates 段的结构 |
| M7 | 闪蒸结果的约定和诊断 | 加不加相数、每相的存在标志、状态和诊断字段；单相时缺失相的组成取什么（复制进料、0、NaN）；灵敏度的排法是否沿用 11.3 | 改 KomFlashResult 的结构，只能在 1.0 前改 |
| M8 | 失败语义 | 11.4 已规定必须返回负状态码；要不要再细分 | 只改文字 |
| M13 | 相的标识 | 沿用汽 = 0、液 = 1；精馏和旧热力学库的数值初始化接口用相反的约定，由适配层转换 | 头文件不用改 |

已经定了、不再列为选项的：模型不能使用全局可变状态（原 M9 的契约部分，4.3）；模型不能直接调热力学引擎
（M10，11.1）；第一期只做一阶导，不做二阶导和 Hessian（M12）。pyomo 怎样选槽（原 M11）属于 pyomo 适配。

---

## 12. 一致性检查

- komcheck（kRto `sdk/kom/komcheck/`）加载一个模型模块，用 testthermo 作热力学，逐项检查本规范：
  版本协商和函数表、未配置和配置的原子性、describe 只读、自由度、雅可比的值和稀疏结构、estimate 保留 known、
  热力学句柄的归还，以及模型交出的每一份 CBOR 都合第 5 节（`data.cbor`）。用法、检查项和测试见 kRto
  `sdk/kom/README.md`。
- komcheck 的输入用例可以写 JSON，按 5.3 转成 CBOR；`.cbor` 文件原样交给模型。
- lastError 和日志的内容目前只记录、不判；名称语法、moduleInfo 的 icon 和 ports 的检查放到 W12。
  确定性（4.4）、线程约定（4.3）komcheck 目前不检查，describe 两次的结果是否相同只记录。
- 示例：heater（模型）、host_demo（宿主）在 kRto `sdk/kom/examples/`，按本规范写，可以当模板。

---

## 13. 第一期不做的事

- Hessian 链路：两个指针保留，平台不调用（D94/10）。
- 求解服务：模型自带的求解在模型内部（D95/E）。
- 诊断命令、复现包。
- describe 结果与 JSON Schema 对齐；errors 里的 `expected`、`actual` 字段。这两项属于 CBOR 的内容，以后加不破坏兼容。
- 热力学的二阶导、液液分相（第三相）。

---

## 附录 A：相对草案 v1 的变化

草案 v1 是 kRto `37cd37e` 的 `docs/model-abi/kom_model.h`（KOM_ABI 1.0）。rc1 的变化：

| # | 变化 | 依据 |
|---|---|---|
| 1 | 头文件挪到根仓库 `include/kom/`；testthermo、komcheck 在 kRto `sdk/kom/` | D95/I |
| 2 | 版本改成 0.1，rc 期间必须完全一致，定稿时改为 1.0 | Q1 |
| 3 | 结构化数据从 JSON 文本改成 CBOR 字节串；签名改成 `(data, size)` 和 `(&data, &size)`；模型和热力学的 describe 改返回 KomStatus（原来出错返回 NULL） | D94/12、Q2 |
| 4 | CBOR 约定和 JSON 视图（第 5 节）；新增 `kom_cbor.h` | D96 |
| 5 | 新增必备的 `KomProblemApi.lastError` 和 `KomModuleApi.modelLastError`，加在表尾 | D94/13、Q7 |
| 6 | `log(host, level, message)` 改成 `log(host, const KomLogRecord*)` | D94/13 |
| 7 | KomConstraint 加 dimension、unit、nominal 和 formula（可以为 NULL） | D94/13、Q3 |
| 8 | 名称从"合法标识符"改成第 9.3 节的语法 | D94/13、N4 |
| 9 | 新增确定性、线程与全局状态、取消的契约 | D94/13、D94/6、D95/E |
| 10 | 配置文档加 `version`，模型负责升级；configure 的结果可以改写 `private`（原来只回 `parameters`，37cd37e `kom_model.h:296-297`） | D94/5、§3.7 |
| 11 | moduleInfo 加 `config_version`、`icon`、`ports`、`doc`；写明定制编辑器的形态和模型包的组成 | D94/5、D95/D、D94/7、D94/8 |
| 12 | schema 加 `bytes`、`vector`、`matrix` 三种类型；`affects: "topology"` 限于改变端口数或热力学槽数的参数 | D96、D94/3 |
| 13 | estimate 的 specs 值是 double，可以声明 `variable`，平台用固定值填；estimate 可以返回 `KOM_ERR_UNSUPPORTED`，平台回退到 initial | D94/2、N2 |
| 14 | KomPortMap 的三个下标都必须有效，没有压力变量的由桥接模块补；端口单位是固定约定 | N1、D94/1 |
| 15 | Hessian 指针保留，写明第一期平台不调用 | D94/10 |
| 16 | 描述结构的布局在大版本内不变，1.0 以后不能再加字段；CBOR 里新增的键读的一方忽略 | 扩展规则 |
| 17 | 热力学一节结构不变，标"待张舵确认"，列出 M1–M8、M13 | 议题 4 |
| 18 | 写明宿主、热力学的句柄和函数表的有效期（4.1）；缓冲区由调用方分配，闪蒸结果由调用 flash 的模型分配（4.1、11.3） | rc1 评审 |
| 19 | 只支持 64 位；结构按自然对齐，用 `#pragma pack(push, 8)` 固定，静态断言核对布局；平台默认的 C 调用约定（2.4） | rc1 评审 |
| 20 | `kom_model.h` 以 C 链接声明 `komGetModule`，C++ 模块不用另写 `extern "C"`（2.1） | rc1 评审 |
