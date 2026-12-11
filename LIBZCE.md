# libzce 库功能说明

libzce 是一个基于 libuv 的 C++ 网络和系统工具库，提供异步 I/O、日志、线程管理等功能。

## 安装位置

- **源码**: `/zdata/cxxproj/libsrc/libzce/`
- **静态库**: `/zdata/cxxproj/libsrc/libzce/build/libzce.a`
- **头文件**: `/zdata/cxxproj/include/zce/`
- **依赖**: libuv1-dev, libssl-dev, libbz2-dev, uuid-dev, zlib1g-dev

## 1. 网络与 I/O

### 核心类

**zce::Reactor** - 事件循环（基于 libuv）
- `onReactorStart()` / `onReactorStop()` - 生命周期钩子
- `scheduleTimer()` - 定时器调度
- `delegate()` - 提交任务到 reactor 线程
- `delegate_delay()` - 延迟任务执行

**zce::IStream** - 双向流基类
- `on_open()` / `on_read()` / `on_close()` - 生命周期回调
- `write()` - 发送数据（支持优先级）
- `link()` - 链接流（如 TCP → HttpStream）

**zce::HttpStream** - HTTP 协议处理器
- 解析 HTTP 请求/响应
- 头部规范化 `to_formula()` (Title-Case)
- URL 编码/解码工具

**zce::Tcp** - TCP 套接字封装
- `connect(addr, port)` - 出站连接，建连超时默认 `DEFAULT_CONNECT_TIMEOUT_SEC`（10 s，含域名解析）；
  超时与连接被拒一样，上层只收到 `on_close()`。建连之后的握手不算在内：TLS 客户端（`zce_ssl`）与
  SOCKS5 客户端（`zce::SocksStream`）各自再给握手 `DEFAULT_CONNECT_TIMEOUT_SEC`，对端接了连接却不应答时
  同样只向上层报 `on_close()`
- `connect(addr, port, timeout_sec)` - 指定建连超时，0 表示交给操作系统（Linux 上对端不应答约 127 s）

**zce::Connector** - 出站连接处理器（`timeoutsec` 默认 0，即不设建连超时）
**zce::Acceptor** - 入站连接监听器（工厂模式）

### 架构模式

流链式架构：
1. `Acceptor` 创建 `Tcp` 套接字
2. `Tcp` 链接到协议处理器（如 `HttpStream`）
3. 通过 `link()` 链接 - 双向 `prev_`/`next_` SmartPtr
4. 所有 I/O 在 `Reactor` 线程中运行
5. 通过 `delegate()` 提交任务实现线程安全

## 2. 日志系统

### C API (zce_log.h)

```c
zlog_init()     // 初始化
zlog_setlevel() // 设置日志级别
ZLOG(level, fmt, ...) // 记录日志
```

**日志级别**: `ZLOG_TRACE`, `ZLOG_DEBUG`, `ZLOG_INFOR`, `ZLOG_WARNI`, `ZLOG_ERROR`, `ZLOG_FATAL`

### C++ API

```cpp
zce::Logger::write(level, args...)  // 流式日志
ZTRACE(), ZDEBUG(), ZINFOR(), ZWARNI(), ZERROR(), ZFATAL()
```

### 断言宏

```cpp
ZCE_ASSERT(condition)
ZCE_ASSERT_TEXT(condition, message)
ZCE_ASSERT_RETURN(condition, return_value)
```

## 3. 线程与并发

### 线程管理

**zce::Thread** - 工作线程基类
- `onThreadStart()` / `onThreadTerminate()` - 生命周期
- `startThread()` / `joinThread()` - 控制
- 优先级: `PRIORITY_HIGHEST` 到 `PRIORITY_LOWEST`

### 同步原语

- `zce::Mutex` - 互斥锁
- `zce::Semaphore` - 信号量
- `acquire()`, `release()`, `try_acquire()`

### 任务系统

- `zce::Task` - 异步工作单元
- `zce::TaskQueue` - 线程安全任务队列
- `zce::TaskResult<T>` - 结果包装器

## 4. 定时器

**zce::Timer** - 定时回调执行
- 单次或重复定时器
- 毫秒精度
- `start(callback)` - 基于 lambda 的执行
- `cancel()` - 停止定时器

## 5. 数据结构

### 容器类

- `zce::Array<T>` - 动态数组
- `zce::List<T>` - 双向链表
- `zce::Ring<T>` - 环形缓冲区
- `zce::Hash<K, V>` - 哈希表
- `zce::SafeMap<K, V>` - 线程安全映射

### 工具结构

- `zce::Any` - 类型擦除值持有者
- `zce::Optional<T>` - 可选值包装器
- `zce::SmartPtr<T>` - 引用计数智能指针

## 6. 序列化

### BSON (zce_bson.h)

```cpp
zce::BsonRef doc;
doc.append("key", value);  // 支持 int32, int64, double, bool, string
```

### ZDS (zds_schema_inc.h)

- 基于模式的二进制序列化
- 稀疏编码（零/默认字段省略）
- KeelBase 使用 ZDS 进行高效数据打包

## 7. 字符串处理

**zce::string_view** - 非拥有字符串引用（C++17 兼容）
- `replace()` - 字符串替换
- 大小写转换、修剪、分割函数

## 8. 系统工具

### 对象管理

- `zce::Object` - 引用计数基类
- `zce::Singleton<T, Mutex>` - 线程安全单例模式；实例放在 libzce 的槽位表里（`zce_singleton_slot`），进程内所有模块（DLL、插件）共用同一份

### 系统功能

- `zce_py_api.h` / libzcepy - 嵌入式 Python（`zce_init_pyenv()`、Python VM、`zce_pybind11.h`）：libzce 是共享库时单独成库 libzcepy，用到它们的程序要同时链 libzcepy；静态的 libzce.a 照旧包含它们
- `zce/lua/*.h` - Lua 5.4.9 编在 libzce 里并从它导出；模块用这里的头文件、链 libzce，不再自己链 Lua
- 共享库 - `cmake -DBUILD_SHARED_LIBS=ON` 出 `libzce.so.<ABI>` / `zce.dll`（libzdl 编在里面）与 `libzcepy.so.<ABI>` / `zcepy.dll`；按路径链 `zce.lib` 的代码自己定义 `ZCE_DLL`（同时链 `zcepy.lib` 的再定义 `ZCEPY_DLL`）并关掉 C4251（`/wd4251`）
- `zce_abi.h` - `ZCE_ABI_VERSION` / `ZCE_BUILD_ID` 与 `zce_abi_check()`：插件加载时核对它与宿主进程里的 libzce 是否用兼容的头文件、同一套编译器 / 标准库 / 配置编出来
- `zce::Process` - 进程管理（KeelHost worker：宿主自己的程序，经 zdp 管道和宿主通信）
- `zce::ChildProcess`（`zce_child_process.h`）- 启动别的程序并等它结束：argv 不经 shell、环境变量叠加在继承的环境上、
  stdout/stderr 经管道回调、退出在输出之后送达；`kill()` 连它启动的进程一起杀（POSIX 进程组 / Windows 作业对象），
  子进程退出时它留下的进程也杀掉。模块要起子进程就用它，不要直接用 libuv、fork 或 CreateProcess
- `zce::Filesystem` - 文件 I/O 辅助
- `zce::CtrlCHandler` - 信号处理
- `zce::Random` - 随机数生成
- `zce::Guid` - UUID 生成

### 加密

- `zce::RSA` - RSA 加密/解密
- `zce::SHA1` - SHA-1 哈希
- `zce::Base64` - base64 编码/解码

### 数据库（zdb）

- `zce::zdb::Database` - SQLite / PostgreSQL 关系库的统一接口（`zdb_rdb.h`）
- SQLite 来自 libzsql（`libsrc/libzsql`，SQLite3 Multiple Ciphers），已编进 libzce，不要再链别的
  SQLite。加密由连接串决定：`app.db?keymode=default`（内置默认密钥）、`keymode=passphrase;dbkey=...`、
  `keymode=keellock;keylabel=main`（KeelLock 软件狗，程序先用 `zsql/zsql_klock.h` 装好提供器）；
  明文旧库加 `migrate=1` 就地加密。直接用 SQLite API 时包含 `zsql/sqlite3.h` 与 `zsql/zsql.h`。

## 9. 协议支持

- **HTTP** - `http_stream.h`
- **WebSocket** - `webs.h`, `whp_stream.h`
- **RTP** (实时传输协议) - `rtp.h`, `rtp_stream.h`
- **RTMP** (实时消息协议) - `rtmp_stream.h`

## 关键头文件参考

| 头文件 | 用途 |
|--------|------|
| `zce_reactor.h` | 事件循环与异步 I/O |
| `http_stream.h` | HTTP 协议处理 |
| `zce_log.h` | 日志系统 |
| `zce_thread.h` | 线程管理 |
| `zce_sync.h` | 同步原语 |
| `zce_timer.h` | 定时器调度 |
| `zce_task.h` | 异步任务执行 |
| `zce_handler.h` | 流基类 |
| `zce_string.h` | 字符串工具 |
| `zce_bson.h` | BSON 序列化 |
| `zce_array.h` | 动态数组 |
| `zce_hash.h` | 哈希表 |
| `zce_safemap.h` | 线程安全映射 |

## 使用建议

**优先使用 libzce 提供的功能，避免重复实现：**

1. **网络服务** - 使用 Reactor + Acceptor + HttpStream，不要自己实现事件循环
2. **日志** - 使用 ZLOG 宏，不要自己实现日志系统
3. **线程池** - 使用 zce::Task + TaskQueue，不要自己实现线程池
4. **定时器** - 使用 zce::Timer，不要用 sleep 循环
5. **子进程** - 使用 zce::ChildProcess，不要自己 fork / CreateProcess / uv_spawn
6. **数据结构** - 优先使用 zce::Array/Hash/SafeMap
7. **序列化** - 使用 BSON 或 ZDS，不要自己实现二进制协议

## CMake 集成示例

```cmake
target_include_directories(your_target PUBLIC
    ${CMAKE_SOURCE_DIR}/../include  # ZCE 头文件
)

target_link_libraries(your_target PUBLIC
    /zdata/cxxproj/libsrc/libzce/build/libzce.a
    uv      # libuv
    ssl     # OpenSSL
    crypto
    pthread
)
```
