/* ***************************************************************
 *  kom_cbor.h   KOM 结构化数据的 CBOR 编解码（只有头文件，C11 / C++17）
 *  -------------------------------------------------------------
 *  KOM 接口（kom_model.h）里的结构化数据一律是 CBOR 字节串：配置文档、describe / configure
 *  的结果、moduleInfo、estimate 的设置、报表、热力学 describe。本文件按 KOM 的 CBOR 约定
 *  （D96，正文见同目录 README.md 的"数据"一节）提供四样东西：
 *
 *    写        KomCborWriter：定长、最短编码；容器的元素个数在 komCborEnd 时补写，
 *              所以写的时候不用先数；映射的键按调用顺序写（规范化时再排序）。
 *    规范化    komCborCanonicalize：按约定校验，并改写成规范形——映射键按编码字节排序、
 *              整数头和长度头取最短、浮点取保值的最短宽度、-0.0 归零、NaN 统一为 f97e00、
 *              不定长改成定长。非规范的输入改写，不拒收；不合约定的输入拒收。
 *    读        KomCborCursor：在定长的文档上逐项读取、按键查找。不定长的文档先规范化。
 *    JSON 视图 komCborToJson：给人看的 JSON（字节串 base64url 不带填充，NaN、±Inf 写成字符串，
 *              超出 ±(2^53-1) 的整数写成字符串，tag 86、tag 40 展开成数组）。
 *
 *  约定（D96）的要点：
 *    - RFC 8949 核心确定性编码（§4.2.1），不用 dCBOR；
 *    - 映射键只许文本串，重复键拒收；整数只许 int64；int 与 double 是不同的值；
 *    - 标签只许 tag 86（float64 小端类型化数组，内容原样保留）和 tag 40（行优先二维矩阵，
 *      [[行, 列], 86(...)]，行列都大于 0）；空矩阵写不带标签的空数组；
 *    - 简单值只许 false、true、null；
 *    - 配置里不许 NaN 和 ±Inf（缺值用 null），结果里允许（KOM_CBOR_MODE_CONFIG / RESULT）；
 *      tag 86 里的值不受这条限制。
 *
 *  全部函数是 static inline，不需要单独编译，不导出任何符号，只用 C 标准库。
 *  内存经 KOM_CBOR_REALLOC / KOM_CBOR_FREE 分配（默认 realloc / free），可以在包含前改掉；
 *  任何一块分配的字节数不超过 KOM_CBOR_SIZE_MAX（默认 SIZE_MAX，可以在包含前改小），超过时报
 *  KOM_CBOR_ERR_NOMEM，乘法都先查溢出。
 *  写入函数的输入（文本、字节串、数值数组、要规范化或转 JSON 的 CBOR）可以指向同一个写入端
 *  自己的缓冲区：追加会让缓冲区搬家，这时先复制一份输入再写。就地规范化用 komCborWriterCanonicalize。
 *  浮点转文字用 snprintf、strtod，要求数值区域设置是 "C"（程序没调过 setlocale 就是）。
 *  错误一律返回负数（KOM_CBOR_ERR_*），成功返回 KOM_CBOR_OK（0）。
 * *************************************************************** */
#ifndef KOM_CBOR_H
#define KOM_CBOR_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef KOM_CBOR_REALLOC
#    define KOM_CBOR_REALLOC(p, n) realloc((p), (n))
#endif
#ifndef KOM_CBOR_FREE
#    define KOM_CBOR_FREE(p) free(p)
#endif

/* 数组、映射最多嵌套的层数，读写两侧相同。标签不算一层：tag 86、tag 40 的形状固定，不再嵌套 */
#define KOM_CBOR_MAX_DEPTH 64

/* 任何一块内部分配（写入端的缓冲区、映射排序用的条目数组、输入的副本）的字节数上限 */
#ifndef KOM_CBOR_SIZE_MAX
#    define KOM_CBOR_SIZE_MAX SIZE_MAX
#endif

/* ---- 错误码 ---- */
#define KOM_CBOR_OK 0
#define KOM_CBOR_ERR_TRUNCATED (-1)      /* 数据不完整 */
#define KOM_CBOR_ERR_MALFORMED (-2)      /* 不合 RFC 8949 的结构：保留值、错位的 break、多余的尾部字节 */
#define KOM_CBOR_ERR_KEY_TYPE (-3)       /* 映射键不是文本串 */
#define KOM_CBOR_ERR_DUPLICATE_KEY (-4)  /* 同一映射里有重复的键 */
#define KOM_CBOR_ERR_INT_RANGE (-5)      /* 整数超出 int64 */
#define KOM_CBOR_ERR_TAG (-6)            /* 白名单以外的标签，或 tag 86 / tag 40 的内容不合约定 */
#define KOM_CBOR_ERR_SIMPLE (-7)         /* undefined 或其他简单值 */
#define KOM_CBOR_ERR_UTF8 (-8)           /* 文本不是合法的 UTF-8 */
#define KOM_CBOR_ERR_NONFINITE (-9)      /* 配置里出现 NaN 或 ±Inf */
#define KOM_CBOR_ERR_DEPTH (-10)         /* 嵌套超过 KOM_CBOR_MAX_DEPTH 层 */
#define KOM_CBOR_ERR_NOMEM (-11)         /* 内存不足 */
#define KOM_CBOR_ERR_TYPE (-12)          /* 读取：数据项的类型不符 */
#define KOM_CBOR_ERR_NOT_FOUND (-13)     /* 读取：没有这个键，或容器是空的 */
#define KOM_CBOR_ERR_USAGE (-14)         /* 写入：容器没有配对，或映射的键值不成对 */
#define KOM_CBOR_ERR_RANGE (-15)         /* 读取：下标越界，或缓冲区太小 */
#define KOM_CBOR_ERR_INDEFINITE (-16)    /* 读取、JSON 视图：不定长的数据项，要先规范化 */

/* ---- 规范化与校验的模式 ---- */
#define KOM_CBOR_MODE_CONFIG 0 /* 配置文档、estimate 设置：不许 NaN 和 ±Inf */
#define KOM_CBOR_MODE_RESULT 1 /* 结果：允许 NaN 和 ±Inf */

/* ---- 数据项的种类（komCborKind） ---- */
#define KOM_CBOR_KIND_INVALID 0 /* 没有数据，或首字节不认识 */
#define KOM_CBOR_KIND_NULL 1
#define KOM_CBOR_KIND_BOOL 2
#define KOM_CBOR_KIND_INT 3
#define KOM_CBOR_KIND_FLOAT 4
#define KOM_CBOR_KIND_TEXT 5
#define KOM_CBOR_KIND_BYTES 6
#define KOM_CBOR_KIND_ARRAY 7
#define KOM_CBOR_KIND_MAP 8
#define KOM_CBOR_KIND_VECTOR 9 /* tag 86 */
#define KOM_CBOR_KIND_MATRIX 10 /* tag 40 */

/* 出错的位置：code 同返回值；offset 是出错的数据项在输入里的字节偏移 */
typedef struct KomCborError {
    int code;
    size_t offset;
} KomCborError;

static inline const char* komCborErrorText(int code) {
    switch (code) {
    case KOM_CBOR_OK:
        return "成功";
    case KOM_CBOR_ERR_TRUNCATED:
        return "数据不完整";
    case KOM_CBOR_ERR_MALFORMED:
        return "CBOR 结构错误";
    case KOM_CBOR_ERR_KEY_TYPE:
        return "映射键不是文本串";
    case KOM_CBOR_ERR_DUPLICATE_KEY:
        return "映射里有重复的键";
    case KOM_CBOR_ERR_INT_RANGE:
        return "整数超出 int64";
    case KOM_CBOR_ERR_TAG:
        return "不允许的标签，或 tag 86 / tag 40 的内容不合约定";
    case KOM_CBOR_ERR_SIMPLE:
        return "不允许的简单值（只许 false、true、null）";
    case KOM_CBOR_ERR_UTF8:
        return "文本不是合法的 UTF-8";
    case KOM_CBOR_ERR_NONFINITE:
        return "配置里不许 NaN 和 ±Inf";
    case KOM_CBOR_ERR_DEPTH:
        return "嵌套太深";
    case KOM_CBOR_ERR_NOMEM:
        return "内存不足";
    case KOM_CBOR_ERR_TYPE:
        return "类型不符";
    case KOM_CBOR_ERR_NOT_FOUND:
        return "没有找到";
    case KOM_CBOR_ERR_USAGE:
        return "写入用法错误（容器没有配对，或映射的键值不成对）";
    case KOM_CBOR_ERR_RANGE:
        return "越界，或缓冲区太小";
    case KOM_CBOR_ERR_INDEFINITE:
        return "不定长的数据项（先规范化）";
    default:
        return "未知错误";
    }
}

/* ================================================================ */
/* 内部工具                                                           */
/* ================================================================ */

static inline uint64_t komCbor_bits(double d) {
    uint64_t b;
    memcpy(&b, &d, sizeof b);
    return b;
}

static inline double komCbor_double(uint64_t b) {
    double d;
    memcpy(&d, &b, sizeof d);
    return d;
}

/* 一个合法 UTF-8 序列的长度；不合法返回 0 */
static inline size_t komCbor_utf8Char(const uint8_t* p, size_t n) {
    const uint8_t c = p[0];
    if (c < 0x80) return 1;
    if (c < 0xc2) return 0; /* 续字节，或 2 字节的超长编码 */
    if (c < 0xe0) return n >= 2 && (p[1] & 0xc0) == 0x80 ? 2 : 0;
    if (c < 0xf0) {
        if (n < 3 || (p[1] & 0xc0) != 0x80 || (p[2] & 0xc0) != 0x80) return 0;
        if (c == 0xe0 && p[1] < 0xa0) return 0; /* 超长 */
        if (c == 0xed && p[1] >= 0xa0) return 0; /* 代理项 */
        return 3;
    }
    if (c < 0xf5) {
        if (n < 4 || (p[1] & 0xc0) != 0x80 || (p[2] & 0xc0) != 0x80 || (p[3] & 0xc0) != 0x80) return 0;
        if (c == 0xf0 && p[1] < 0x90) return 0; /* 超长 */
        if (c == 0xf4 && p[1] >= 0x90) return 0; /* 超过 U+10FFFF */
        return 4;
    }
    return 0;
}

static inline int komCbor_utf8Valid(const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i < n) {
        const size_t k = komCbor_utf8Char(p + i, n - i);
        if (k == 0) return 0;
        i += k;
    }
    return 1;
}

/* 半精度位模式转 double（精确） */
static inline double komCbor_halfToDouble(uint16_t h) {
    const uint64_t sign = (uint64_t)(h >> 15) << 63;
    const unsigned exp = (h >> 10) & 0x1fu;
    const uint64_t mant = h & 0x3ffu;
    if (exp == 0) {
        const double v = (double)mant * (1.0 / 16777216.0); /* mant * 2^-24，乘积精确 */
        return sign ? -v : v;
    }
    if (exp == 31) return komCbor_double(sign | 0x7ff0000000000000ull | (mant << 42));
    return komCbor_double(sign | ((uint64_t)(exp - 15 + 1023) << 52) | (mant << 42));
}

static inline double komCbor_floatToDouble(uint32_t f) {
    float v;
    memcpy(&v, &f, sizeof v);
    return (double)v;
}

/* 有限、非零的 double 能否不丢值地写成 f16 / f32；能就给出位模式。
 * 双精度次正规数（exp 为 0）比 f32 能表示的最小值还小，不在此列。 */
static inline int komCbor_toHalf(uint64_t b, uint16_t* out) {
    const uint64_t sign = b >> 63;
    const int exp = (int)((b >> 52) & 0x7ff);
    const uint64_t mant = b & 0x000fffffffffffffull;
    if (exp == 0) return 0;
    const int e = exp - 1023;
    if (e >= -14 && e <= 15) {
        if (mant & ((1ull << 42) - 1)) return 0;
        *out = (uint16_t)((sign << 15) | ((uint64_t)(e + 15) << 10) | (mant >> 42));
        return 1;
    }
    if (e >= -24 && e < -14) {
        const uint64_t sig = (1ull << 52) | mant;
        const int shift = 28 - e; /* 43 .. 52 */
        if (sig & ((1ull << shift) - 1)) return 0;
        *out = (uint16_t)((sign << 15) | (sig >> shift));
        return 1;
    }
    return 0;
}

static inline int komCbor_toSingle(uint64_t b, uint32_t* out) {
    const uint64_t sign = b >> 63;
    const int exp = (int)((b >> 52) & 0x7ff);
    const uint64_t mant = b & 0x000fffffffffffffull;
    if (exp == 0) return 0;
    const int e = exp - 1023;
    if (e >= -126 && e <= 127) {
        if (mant & ((1ull << 29) - 1)) return 0;
        *out = (uint32_t)((sign << 31) | ((uint64_t)(e + 127) << 23) | (mant >> 29));
        return 1;
    }
    if (e >= -149 && e < -126) {
        const uint64_t sig = (1ull << 52) | mant;
        const int shift = -97 - e; /* 30 .. 52 */
        if (sig & ((1ull << shift) - 1)) return 0;
        *out = (uint32_t)((sign << 31) | (sig >> shift));
        return 1;
    }
    return 0;
}

/* ================================================================ */
/* 写                                                                 */
/* ================================================================ */

typedef struct KomCborOpenContainer {
    size_t start;   /* 内容在 data 里的起点；头在 End 时插到这里 */
    uint64_t items; /* 已写的数据项个数（映射按键、值分别计） */
    int is_map;
} KomCborOpenContainer;

/* 可增长的输出缓冲区。data 由写入方持有：reset 后可以复用，free 后释放。
 * 第一次出错后 error 记下错误码，之后的写入都被忽略。 */
typedef struct KomCborWriter {
    uint8_t* data;
    size_t size;
    size_t capacity;
    int error;
    int depth;
    KomCborOpenContainer open[KOM_CBOR_MAX_DEPTH];
} KomCborWriter;

static inline void komCborWriterInit(KomCborWriter* w) {
    memset(w, 0, sizeof *w);
}

/* 清空内容和错误，保留已分配的内存 */
static inline void komCborWriterReset(KomCborWriter* w) {
    w->size = 0;
    w->error = KOM_CBOR_OK;
    w->depth = 0;
}

static inline void komCborWriterFree(KomCborWriter* w) {
    KOM_CBOR_FREE(w->data);
    komCborWriterInit(w);
}

static inline void komCbor_fail(KomCborWriter* w, int code) {
    if (w->error == KOM_CBOR_OK) w->error = code;
}

/* 保证还能再放 n 个字节（多留一个字节给 JSON 视图的结尾 NUL） */
static inline int komCbor_reserve(KomCborWriter* w, size_t n) {
    if (w->error != KOM_CBOR_OK) return 0;
    if (w->size >= KOM_CBOR_SIZE_MAX || n > KOM_CBOR_SIZE_MAX - w->size - 1) {
        komCbor_fail(w, KOM_CBOR_ERR_NOMEM);
        return 0;
    }
    const size_t need = w->size + n + 1;
    if (need <= w->capacity) return 1;
    size_t cap = w->capacity < 64 ? 64 : w->capacity;
    while (cap < need) cap = cap > KOM_CBOR_SIZE_MAX / 2 ? need : cap * 2;
    if (cap > KOM_CBOR_SIZE_MAX) cap = need;
    uint8_t* p = (uint8_t*)KOM_CBOR_REALLOC(w->data, cap);
    if (p == NULL) {
        komCbor_fail(w, KOM_CBOR_ERR_NOMEM);
        return 0;
    }
    w->data = p;
    w->capacity = cap;
    return 1;
}

static inline void komCbor_raw(KomCborWriter* w, const void* p, size_t n) {
    if (n == 0 || !komCbor_reserve(w, n)) return;
    memcpy(w->data + w->size, p, n);
    w->size += n;
}

/* count 个 size 字节的元素：字节数超过 KOM_CBOR_SIZE_MAX（含乘法溢出）时不分配，返回 NULL */
static inline void* komCbor_reallocArray(void* p, size_t count, size_t size) {
    if (size != 0 && count > KOM_CBOR_SIZE_MAX / size) return NULL;
    return KOM_CBOR_REALLOC(p, count * size);
}

/* src[0..n) 和 w 的缓冲区重叠吗：重叠时，追加引起的扩容会让 src 失效 */
static inline int komCbor_aliases(const KomCborWriter* w, const void* src, size_t n) {
    if (w->data == NULL || src == NULL || n == 0) return 0;
    const uintptr_t a = (uintptr_t)src, b = (uintptr_t)w->data;
    return a < b + w->capacity && b < a + n;
}

/* 输入的副本，用完 KOM_CBOR_FREE；内存不足时给 w 记 KOM_CBOR_ERR_NOMEM，返回 NULL */
static inline void* komCbor_dup(KomCborWriter* w, const void* src, size_t n) {
    void* copy = n > KOM_CBOR_SIZE_MAX ? NULL : KOM_CBOR_REALLOC(NULL, n);
    if (copy == NULL) {
        komCbor_fail(w, KOM_CBOR_ERR_NOMEM);
        return NULL;
    }
    memcpy(copy, src, n);
    return copy;
}

/* 编码头：主类型 + 参数，取最短；返回字节数（1..9） */
static inline size_t komCbor_encodeHead(uint8_t* out, unsigned major, uint64_t v) {
    const uint8_t m = (uint8_t)(major << 5);
    if (v < 24) {
        out[0] = (uint8_t)(m | (uint8_t)v);
        return 1;
    }
    if (v <= 0xffu) {
        out[0] = (uint8_t)(m | 24u);
        out[1] = (uint8_t)v;
        return 2;
    }
    if (v <= 0xffffu) {
        out[0] = (uint8_t)(m | 25u);
        out[1] = (uint8_t)(v >> 8);
        out[2] = (uint8_t)v;
        return 3;
    }
    if (v <= 0xffffffffu) {
        out[0] = (uint8_t)(m | 26u);
        for (int k = 0; k < 4; ++k) out[1 + k] = (uint8_t)(v >> (8 * (3 - k)));
        return 5;
    }
    out[0] = (uint8_t)(m | 27u);
    for (int k = 0; k < 8; ++k) out[1 + k] = (uint8_t)(v >> (8 * (7 - k)));
    return 9;
}

static inline void komCbor_head(KomCborWriter* w, unsigned major, uint64_t v) {
    uint8_t h[9];
    komCbor_raw(w, h, komCbor_encodeHead(h, major, v));
}

/* 当前容器多了一个数据项 */
static inline void komCbor_count(KomCborWriter* w) {
    if (w->depth > 0) ++w->open[w->depth - 1].items;
}

/* 规范的浮点：NaN 写 f97e00，-0.0 写 0.0，其余取保值的最短宽度 */
static inline void komCbor_float(KomCborWriter* w, double v) {
    const uint64_t b = komCbor_bits(v);
    uint8_t out[9];
    size_t n;
    uint16_t h;
    uint32_t f;
    if ((b & 0x7ff0000000000000ull) == 0x7ff0000000000000ull) {
        out[0] = 0xf9;
        if (b & 0x000fffffffffffffull) { /* NaN */
            out[1] = 0x7e;
        } else {
            out[1] = (b >> 63) ? 0xfc : 0x7c;
        }
        out[2] = 0x00;
        n = 3;
    } else if ((b & 0x7fffffffffffffffull) == 0) {
        out[0] = 0xf9;
        out[1] = 0x00;
        out[2] = 0x00;
        n = 3;
    } else if (komCbor_toHalf(b, &h)) {
        out[0] = 0xf9;
        out[1] = (uint8_t)(h >> 8);
        out[2] = (uint8_t)h;
        n = 3;
    } else if (komCbor_toSingle(b, &f)) {
        out[0] = 0xfa;
        for (int k = 0; k < 4; ++k) out[1 + k] = (uint8_t)(f >> (8 * (3 - k)));
        n = 5;
    } else {
        out[0] = 0xfb;
        for (int k = 0; k < 8; ++k) out[1 + k] = (uint8_t)(b >> (8 * (7 - k)));
        n = 9;
    }
    komCbor_raw(w, out, n);
}

/* tag 86 的内容：n 个 double 按小端写成字节串 */
static inline void komCbor_vectorBody(KomCborWriter* w, const double* values, size_t n) {
    static const uint8_t kTag86[] = {0xd8, 0x56};
    komCbor_raw(w, kTag86, 2);
    if (n > SIZE_MAX / 8) {
        komCbor_fail(w, KOM_CBOR_ERR_NOMEM);
        return;
    }
    komCbor_head(w, 2, (uint64_t)n * 8);
    if (n == 0 || !komCbor_reserve(w, n * 8)) return;
    for (size_t i = 0; i < n; ++i) {
        const uint64_t b = komCbor_bits(values[i]);
        for (int k = 0; k < 8; ++k) w->data[w->size++] = (uint8_t)(b >> (8 * k));
    }
}

static inline void komCborWriteNull(KomCborWriter* w) {
    static const uint8_t kNull = 0xf6;
    komCbor_raw(w, &kNull, 1);
    komCbor_count(w);
}

static inline void komCborWriteBool(KomCborWriter* w, int value) {
    const uint8_t b = value ? 0xf5 : 0xf4;
    komCbor_raw(w, &b, 1);
    komCbor_count(w);
}

static inline void komCborWriteInt(KomCborWriter* w, int64_t value) {
    if (value >= 0) {
        komCbor_head(w, 0, (uint64_t)value);
    } else {
        komCbor_head(w, 1, (uint64_t)(-1 - value));
    }
    komCbor_count(w);
}

/* 浮点按规范形写：保值的最短宽度，-0.0 写成 0.0，NaN 写成 f97e00 */
static inline void komCborWriteFloat(KomCborWriter* w, double value) {
    komCbor_float(w, value);
    komCbor_count(w);
}

/* 文本（UTF-8）。不合法的 UTF-8 记为 KOM_CBOR_ERR_UTF8 */
static inline void komCborWriteTextN(KomCborWriter* w, const char* text, size_t n) {
    if (komCbor_aliases(w, text, n)) {
        void* copy = komCbor_dup(w, text, n);
        if (copy == NULL) return;
        komCborWriteTextN(w, (const char*)copy, n);
        KOM_CBOR_FREE(copy);
        return;
    }
    if (n > 0 && !komCbor_utf8Valid((const uint8_t*)text, n)) {
        komCbor_fail(w, KOM_CBOR_ERR_UTF8);
        return;
    }
    komCbor_head(w, 3, n);
    komCbor_raw(w, text, n);
    komCbor_count(w);
}

static inline void komCborWriteText(KomCborWriter* w, const char* text) {
    komCborWriteTextN(w, text, strlen(text));
}

static inline void komCborWriteBytes(KomCborWriter* w, const void* data, size_t n) {
    if (komCbor_aliases(w, data, n)) {
        void* copy = komCbor_dup(w, data, n);
        if (copy == NULL) return;
        komCborWriteBytes(w, copy, n);
        KOM_CBOR_FREE(copy);
        return;
    }
    komCbor_head(w, 2, n);
    komCbor_raw(w, data, n);
    komCbor_count(w);
}

/* 数值数组：tag 86（float64 小端），值原样写（-0.0、NaN 的载荷都保留） */
static inline void komCborWriteVector(KomCborWriter* w, const double* values, size_t n) {
    if (n <= SIZE_MAX / sizeof(double) && komCbor_aliases(w, values, n * sizeof(double))) {
        void* copy = komCbor_dup(w, values, n * sizeof(double));
        if (copy == NULL) return;
        komCborWriteVector(w, (const double*)copy, n);
        KOM_CBOR_FREE(copy);
        return;
    }
    komCbor_vectorBody(w, values, n);
    komCbor_count(w);
}

/* 矩阵：values 按行优先存 rows*cols 个。写成 tag 40 [[rows, cols], 86(...)]；
 * 行或列为 0 时写不带标签的空数组（tag 40 的维数不能为 0） */
static inline void komCborWriteMatrix(KomCborWriter* w, const double* values, size_t rows, size_t cols) {
    if (rows != 0 && cols != 0 && rows <= SIZE_MAX / cols && rows * cols <= SIZE_MAX / sizeof(double) &&
        komCbor_aliases(w, values, rows * cols * sizeof(double))) {
        void* copy = komCbor_dup(w, values, rows * cols * sizeof(double));
        if (copy == NULL) return;
        komCborWriteMatrix(w, (const double*)copy, rows, cols);
        KOM_CBOR_FREE(copy);
        return;
    }
    if (rows == 0 || cols == 0) {
        static const uint8_t kEmpty = 0x80;
        komCbor_raw(w, &kEmpty, 1);
    } else if (rows > SIZE_MAX / cols) {
        komCbor_fail(w, KOM_CBOR_ERR_NOMEM);
        return;
    } else {
        static const uint8_t kTag40[] = {0xd8, 0x28, 0x82, 0x82};
        komCbor_raw(w, kTag40, 4);
        komCbor_head(w, 0, rows);
        komCbor_head(w, 0, cols);
        komCbor_vectorBody(w, values, rows * cols);
    }
    komCbor_count(w);
}

static inline void komCbor_begin(KomCborWriter* w, int is_map) {
    if (w->error != KOM_CBOR_OK) return;
    if (w->depth >= KOM_CBOR_MAX_DEPTH) {
        komCbor_fail(w, KOM_CBOR_ERR_DEPTH);
        return;
    }
    komCbor_count(w);
    KomCborOpenContainer* c = &w->open[w->depth++];
    c->start = w->size;
    c->items = 0;
    c->is_map = is_map;
}

static inline void komCborBeginArray(KomCborWriter* w) {
    komCbor_begin(w, 0);
}

/* 映射：之后交替写键（文本）和值 */
static inline void komCborBeginMap(KomCborWriter* w) {
    komCbor_begin(w, 1);
}

/* 结束最近一个容器：数出个数，把头插到内容前面 */
static inline void komCborEnd(KomCborWriter* w) {
    if (w->error != KOM_CBOR_OK) return;
    if (w->depth == 0) {
        komCbor_fail(w, KOM_CBOR_ERR_USAGE);
        return;
    }
    const KomCborOpenContainer c = w->open[--w->depth];
    if (c.is_map && (c.items % 2) != 0) {
        komCbor_fail(w, KOM_CBOR_ERR_USAGE);
        return;
    }
    uint8_t h[9];
    const size_t hn = komCbor_encodeHead(h, c.is_map ? 5u : 4u, c.is_map ? c.items / 2 : c.items);
    if (!komCbor_reserve(w, hn)) return;
    memmove(w->data + c.start + hn, w->data + c.start, w->size - c.start);
    memcpy(w->data + c.start, h, hn);
    w->size += hn;
}

/* 写完后调用：有错误或容器没关返回错误码，否则 KOM_CBOR_OK */
static inline int komCborWriterFinish(KomCborWriter* w) {
    if (w->error != KOM_CBOR_OK) return w->error;
    if (w->depth != 0) {
        komCbor_fail(w, KOM_CBOR_ERR_USAGE);
        return w->error;
    }
    return KOM_CBOR_OK;
}


/* ================================================================ */
/* 规范化与校验                                                       */
/* ================================================================ */

typedef struct KomCbor_Parse {
    const uint8_t* data;
    size_t size;
    size_t pos;
    int mode;
    KomCborWriter* out;
    KomCborError* err;
} KomCbor_Parse;

static inline int komCbor_error(KomCbor_Parse* p, int code, size_t offset) {
    if (p->err->code == KOM_CBOR_OK) {
        p->err->code = code;
        p->err->offset = offset;
    }
    return code;
}

/* 写入一侧出了错（内存不足、嵌套太深）就转成解析错误 */
static inline int komCbor_outOk(KomCbor_Parse* p, size_t at) {
    if (p->out->error == KOM_CBOR_OK) return KOM_CBOR_OK;
    return komCbor_error(p, p->out->error, at);
}

/* 读一个头：主类型、附加信息、参数。ai 为 31（不定长、break）时 *value 为 0 */
static inline int komCbor_readHead(KomCbor_Parse* p, unsigned* major, unsigned* ai, uint64_t* value) {
    const size_t at = p->pos;
    if (p->pos >= p->size) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, at);
    const uint8_t ib = p->data[p->pos++];
    *major = (unsigned)(ib >> 5);
    *ai = ib & 31u;
    *value = 0;
    if (*ai < 24) {
        *value = *ai;
        return KOM_CBOR_OK;
    }
    if (*ai == 31) return KOM_CBOR_OK;
    if (*ai > 27) return komCbor_error(p, KOM_CBOR_ERR_MALFORMED, at);
    const size_t n = (size_t)1 << (*ai - 24);
    if (p->size - p->pos < n) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, at);
    uint64_t v = 0;
    for (size_t k = 0; k < n; ++k) v = (v << 8) | p->data[p->pos + k];
    p->pos += n;
    *value = v;
    return KOM_CBOR_OK;
}

/* 字节串或文本（头已读过）：写出最短的头和全部内容，不计数。不定长的分块拼起来。
 * 文本逐块查 UTF-8（RFC 8949 §3.2.3：一个字符不能跨块）。*total 给出内容长度。 */
static inline int komCbor_stringBody(KomCbor_Parse* p, unsigned major, unsigned ai, uint64_t len, size_t at,
                                     size_t* total) {
    KomCborWriter* w = p->out;
    if (ai != 31) {
        if (len > p->size - p->pos) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, at);
        if (major == 3 && !komCbor_utf8Valid(p->data + p->pos, (size_t)len)) {
            return komCbor_error(p, KOM_CBOR_ERR_UTF8, at);
        }
        komCbor_head(w, major, len);
        komCbor_raw(w, p->data + p->pos, (size_t)len);
        p->pos += (size_t)len;
        *total = (size_t)len;
        return komCbor_outOk(p, at);
    }
    const size_t start = w->size;
    size_t sum = 0;
    for (;;) {
        const size_t chunk_at = p->pos;
        if (p->pos >= p->size) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, chunk_at);
        if (p->data[p->pos] == 0xff) {
            ++p->pos;
            break;
        }
        unsigned cm, cai;
        uint64_t clen;
        const int rc = komCbor_readHead(p, &cm, &cai, &clen);
        if (rc != KOM_CBOR_OK) return rc;
        if (cm != major || cai == 31) return komCbor_error(p, KOM_CBOR_ERR_MALFORMED, chunk_at);
        if (clen > p->size - p->pos) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, chunk_at);
        if (major == 3 && !komCbor_utf8Valid(p->data + p->pos, (size_t)clen)) {
            return komCbor_error(p, KOM_CBOR_ERR_UTF8, chunk_at);
        }
        komCbor_raw(w, p->data + p->pos, (size_t)clen);
        p->pos += (size_t)clen;
        sum += (size_t)clen;
    }
    if (komCbor_outOk(p, at) != KOM_CBOR_OK) return p->err->code;
    uint8_t h[9];
    const size_t hn = komCbor_encodeHead(h, major, sum);
    if (!komCbor_reserve(w, hn)) return komCbor_outOk(p, at);
    memmove(w->data + start + hn, w->data + start, sum);
    memcpy(w->data + start, h, hn);
    w->size += hn;
    *total = sum;
    return KOM_CBOR_OK;
}

/* tag 86 的内容（标签头已读过）：必须是字节串，长度是 8 的倍数。写出 d8 56 和字节串，不计数 */
static inline int komCbor_tag86Body(KomCbor_Parse* p, size_t tag_at, size_t* elements) {
    const size_t at = p->pos;
    unsigned major, ai;
    uint64_t len;
    int rc = komCbor_readHead(p, &major, &ai, &len);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 2) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    static const uint8_t kTag86[] = {0xd8, 0x56};
    komCbor_raw(p->out, kTag86, 2);
    size_t total = 0;
    rc = komCbor_stringBody(p, 2, ai, len, at, &total);
    if (rc != KOM_CBOR_OK) return rc;
    if (total % 8 != 0) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    *elements = total / 8;
    return KOM_CBOR_OK;
}

/* 数组头（定长或不定长）里的下一个元素：还有返回 1，到头返回 0，出错返回负数 */
static inline int komCbor_more(KomCbor_Parse* p, unsigned ai, uint64_t n, uint64_t k) {
    if (ai != 31) return k < n ? 1 : 0;
    if (p->pos >= p->size) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, p->pos);
    if (p->data[p->pos] == 0xff) {
        ++p->pos;
        return 0;
    }
    return 1;
}

/* 定长容器的个数不能超过剩下的字节数（每个数据项至少 1 字节），免得按伪造的个数分配内存 */
static inline int komCbor_plausible(KomCbor_Parse* p, unsigned ai, uint64_t n, uint64_t per_item, size_t at) {
    if (ai == 31) return KOM_CBOR_OK;
    if (n > (p->size - p->pos) / per_item) return komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, at);
    return KOM_CBOR_OK;
}

/* tag 40 的内容（标签头已读过）：[[行, 列], 86(...)]，行列为正整数，元素个数 = 行 * 列 */
static inline int komCbor_tag40Body(KomCbor_Parse* p, size_t tag_at) {
    unsigned major, ai, dmajor, dai;
    uint64_t n, dn;
    int rc = komCbor_readHead(p, &major, &ai, &n);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 4 || (ai != 31 && n != 2)) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    /* 第 1 项：维数 */
    if (komCbor_more(p, ai, n, 0) != 1) return p->err->code != KOM_CBOR_OK ? p->err->code : komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    rc = komCbor_readHead(p, &dmajor, &dai, &dn);
    if (rc != KOM_CBOR_OK) return rc;
    if (dmajor != 4 || (dai != 31 && dn != 2)) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    uint64_t dims[2] = {0, 0};
    for (uint64_t k = 0; k < 3; ++k) {
        const int more = komCbor_more(p, dai, dn, k);
        if (more < 0) return more;
        if ((k < 2 && more == 0) || (k == 2 && more == 1)) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
        if (k == 2) break;
        unsigned vm, vai;
        uint64_t v;
        rc = komCbor_readHead(p, &vm, &vai, &v);
        if (rc != KOM_CBOR_OK) return rc;
        if (vm != 0 || vai == 31 || v == 0) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
        dims[k] = v;
    }
    /* 第 2 项：元素，必须是 tag 86 */
    if (komCbor_more(p, ai, n, 1) != 1) return p->err->code != KOM_CBOR_OK ? p->err->code : komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    {
        unsigned tm, tai;
        uint64_t tag;
        rc = komCbor_readHead(p, &tm, &tai, &tag);
        if (rc != KOM_CBOR_OK) return rc;
        if (tm != 6 || tai == 31 || tag != 86) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    }
    static const uint8_t kTag40[] = {0xd8, 0x28, 0x82, 0x82};
    komCbor_raw(p->out, kTag40, 4);
    komCbor_head(p->out, 0, dims[0]);
    komCbor_head(p->out, 0, dims[1]);
    size_t elements = 0;
    rc = komCbor_tag86Body(p, tag_at, &elements);
    if (rc != KOM_CBOR_OK) return rc;
    if (dims[0] > UINT64_MAX / dims[1] || dims[0] * dims[1] != (uint64_t)elements) {
        return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    }
    /* 外层数组只能有两项 */
    const int more = komCbor_more(p, ai, n, 2);
    if (more < 0) return more;
    if (more == 1) return komCbor_error(p, KOM_CBOR_ERR_TAG, tag_at);
    return komCbor_outOk(p, tag_at);
}

typedef struct KomCbor_Entry {
    size_t key; /* 规范形的键在输出里的偏移 */
    size_t key_len;
    size_t len; /* 键加值的总长 */
    size_t at;  /* 键在输入里的偏移 */
} KomCbor_Entry;

/* 按键的编码字节比较（RFC 8949 §4.2.1：字节序；只有文本键时与长度优先序相同） */
static inline int komCbor_keyLess(const uint8_t* base, const KomCbor_Entry* a, const KomCbor_Entry* b) {
    const size_t n = a->key_len < b->key_len ? a->key_len : b->key_len;
    const int c = memcmp(base + a->key, base + b->key, n);
    if (c != 0) return c < 0;
    return a->key_len < b->key_len;
}

/* 归并排序（稳定，O(n log n)），比较要用输出缓冲区，所以不用 qsort */
static inline void komCbor_sortEntries(const uint8_t* base, KomCbor_Entry* e, KomCbor_Entry* tmp, size_t n) {
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * width) {
            const size_t mid = lo + width < n ? lo + width : n;
            const size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
            size_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi) tmp[k++] = komCbor_keyLess(base, &e[j], &e[i]) ? e[j++] : e[i++];
            while (i < mid) tmp[k++] = e[i++];
            while (j < hi) tmp[k++] = e[j++];
        }
        memcpy(e, tmp, n * sizeof *e);
    }
}

static inline int komCbor_item(KomCbor_Parse* p, int depth);

static inline int komCbor_map(KomCbor_Parse* p, unsigned ai, uint64_t n, size_t at, int depth) {
    KomCborWriter* w = p->out;
    int rc = komCbor_plausible(p, ai, n, 2, at);
    if (rc != KOM_CBOR_OK) return rc;
    komCborBeginMap(w);
    if ((rc = komCbor_outOk(p, at)) != KOM_CBOR_OK) return rc;
    const size_t region = w->size;
    /* 定长时 n 已由 komCbor_plausible 限在剩余字节数的一半以内，n + 1 不会溢出；
     * 条目数组的字节数由 komCbor_reallocArray 查溢出和上限 */
    size_t cap = ai == 31 ? 8 : (size_t)n + 1, count = 0;
    KomCbor_Entry* e = (KomCbor_Entry*)komCbor_reallocArray(NULL, cap, sizeof *e);
    if (e == NULL) return komCbor_error(p, KOM_CBOR_ERR_NOMEM, at);
    for (uint64_t k = 0;; ++k) {
        const int more = komCbor_more(p, ai, n, k);
        if (more < 0) {
            rc = more;
            break;
        }
        if (more == 0) break;
        if (count == cap) {
            KomCbor_Entry* bigger =
                cap > SIZE_MAX / 2 ? NULL : (KomCbor_Entry*)komCbor_reallocArray(e, 2 * cap, sizeof *e);
            if (bigger == NULL) {
                rc = komCbor_error(p, KOM_CBOR_ERR_NOMEM, p->pos);
                break;
            }
            e = bigger;
            cap *= 2;
        }
        KomCbor_Entry* x = &e[count];
        x->at = p->pos;
        if (p->pos >= p->size) {
            rc = komCbor_error(p, KOM_CBOR_ERR_TRUNCATED, p->pos);
            break;
        }
        if ((p->data[p->pos] >> 5) != 3) {
            rc = komCbor_error(p, KOM_CBOR_ERR_KEY_TYPE, p->pos);
            break;
        }
        x->key = w->size;
        if ((rc = komCbor_item(p, depth + 1)) != KOM_CBOR_OK) break;
        x->key_len = w->size - x->key;
        if (ai == 31 && p->pos < p->size && p->data[p->pos] == 0xff) {
            rc = komCbor_error(p, KOM_CBOR_ERR_MALFORMED, p->pos); /* 有键没有值 */
            break;
        }
        if ((rc = komCbor_item(p, depth + 1)) != KOM_CBOR_OK) break;
        x->len = w->size - x->key;
        ++count;
    }
    if (rc == KOM_CBOR_OK && count > 1) {
        KomCbor_Entry* tmp = (KomCbor_Entry*)komCbor_reallocArray(NULL, count, sizeof *tmp);
        uint8_t* copy = (uint8_t*)KOM_CBOR_REALLOC(NULL, w->size - region);
        if (tmp == NULL || copy == NULL) {
            rc = komCbor_error(p, KOM_CBOR_ERR_NOMEM, at);
        } else {
            komCbor_sortEntries(w->data, e, tmp, count);
            for (size_t k = 1; k < count && rc == KOM_CBOR_OK; ++k) {
                if (e[k].key_len == e[k - 1].key_len &&
                    memcmp(w->data + e[k].key, w->data + e[k - 1].key, e[k].key_len) == 0) {
                    rc = komCbor_error(p, KOM_CBOR_ERR_DUPLICATE_KEY, e[k].at > e[k - 1].at ? e[k].at : e[k - 1].at);
                }
            }
            if (rc == KOM_CBOR_OK) {
                size_t off = 0;
                for (size_t k = 0; k < count; ++k) {
                    memcpy(copy + off, w->data + e[k].key, e[k].len);
                    off += e[k].len;
                }
                memcpy(w->data + region, copy, off);
            }
        }
        KOM_CBOR_FREE(tmp);
        KOM_CBOR_FREE(copy);
    }
    KOM_CBOR_FREE(e);
    if (rc != KOM_CBOR_OK) return rc;
    komCborEnd(w);
    return komCbor_outOk(p, at);
}

/* 读一个数据项，把规范形追加到 p->out，作为当前容器的一项计数。depth 是外面套着的容器层数 */
static inline int komCbor_item(KomCbor_Parse* p, int depth) {
    KomCborWriter* w = p->out;
    const size_t at = p->pos;
    unsigned major, ai;
    uint64_t v;
    int rc = komCbor_readHead(p, &major, &ai, &v);
    if (rc != KOM_CBOR_OK) return rc;
    switch (major) {
    case 0:
    case 1:
        if (ai == 31) return komCbor_error(p, KOM_CBOR_ERR_MALFORMED, at);
        if (v > (uint64_t)INT64_MAX) return komCbor_error(p, KOM_CBOR_ERR_INT_RANGE, at);
        komCborWriteInt(w, major == 0 ? (int64_t)v : -1 - (int64_t)v);
        return komCbor_outOk(p, at);
    case 2:
    case 3: {
        size_t total = 0;
        rc = komCbor_stringBody(p, major, ai, v, at, &total);
        if (rc == KOM_CBOR_OK) komCbor_count(w);
        return rc;
    }
    case 4: {
        if (depth + 1 > KOM_CBOR_MAX_DEPTH) return komCbor_error(p, KOM_CBOR_ERR_DEPTH, at);
        rc = komCbor_plausible(p, ai, v, 1, at);
        if (rc != KOM_CBOR_OK) return rc;
        komCborBeginArray(w);
        if ((rc = komCbor_outOk(p, at)) != KOM_CBOR_OK) return rc;
        for (uint64_t k = 0;; ++k) {
            const int more = komCbor_more(p, ai, v, k);
            if (more < 0) return more;
            if (more == 0) break;
            if ((rc = komCbor_item(p, depth + 1)) != KOM_CBOR_OK) return rc;
        }
        komCborEnd(w);
        return komCbor_outOk(p, at);
    }
    case 5:
        if (depth + 1 > KOM_CBOR_MAX_DEPTH) return komCbor_error(p, KOM_CBOR_ERR_DEPTH, at);
        return komCbor_map(p, ai, v, at, depth);
    case 6:
        /* tag 86、tag 40 的形状固定，不递归，不算一层（与写入一侧相同） */
        if (ai == 31) return komCbor_error(p, KOM_CBOR_ERR_MALFORMED, at);
        if (v == 86) {
            size_t elements = 0;
            rc = komCbor_tag86Body(p, at, &elements);
        } else if (v == 40) {
            rc = komCbor_tag40Body(p, at);
        } else {
            return komCbor_error(p, KOM_CBOR_ERR_TAG, at);
        }
        if (rc == KOM_CBOR_OK) komCbor_count(w);
        return rc;
    default: /* 7：简单值、浮点 */
        switch (ai) {
        case 20:
        case 21:
            komCborWriteBool(w, ai == 21);
            return komCbor_outOk(p, at);
        case 22:
            komCborWriteNull(w);
            return komCbor_outOk(p, at);
        case 24:
            return komCbor_error(p, v < 32 ? KOM_CBOR_ERR_MALFORMED : KOM_CBOR_ERR_SIMPLE, at);
        case 25:
        case 26:
        case 27: {
            const double d = ai == 25   ? komCbor_halfToDouble((uint16_t)v)
                             : ai == 26 ? komCbor_floatToDouble((uint32_t)v)
                                        : komCbor_double(v);
            const uint64_t b = komCbor_bits(d);
            if (p->mode == KOM_CBOR_MODE_CONFIG && (b & 0x7ff0000000000000ull) == 0x7ff0000000000000ull) {
                return komCbor_error(p, KOM_CBOR_ERR_NONFINITE, at);
            }
            komCborWriteFloat(w, d);
            return komCbor_outOk(p, at);
        }
        case 28:
        case 29:
        case 30:
        case 31: /* 不在不定长容器里的 break */
            return komCbor_error(p, KOM_CBOR_ERR_MALFORMED, at);
        default: /* 0..19、23（undefined） */
            return komCbor_error(p, KOM_CBOR_ERR_SIMPLE, at);
        }
    }
}

/* 校验 data[0..size) 是一个合约定的数据项，把它的规范形追加到 out（out 正在写容器时，
 * 规范形算作那个容器的一项）。data 可以指向 out 自己的缓冲区（先复制一份）。成功返回 KOM_CBOR_OK；失败返回错误码，err（可以为 NULL）
 * 给出位置，out 恢复成调用前的内容。非规范的写法改写，不拒收。 */
static inline int komCborCanonicalize(const uint8_t* data, size_t size, int mode, KomCborWriter* out,
                                      KomCborError* err) {
    KomCborError local;
    if (err == NULL) err = &local;
    err->code = KOM_CBOR_OK;
    err->offset = 0;
    if (out->error != KOM_CBOR_OK) {
        err->code = out->error;
        return out->error;
    }
    if (komCbor_aliases(out, data, size)) {
        void* copy = komCbor_dup(out, data, size);
        if (copy == NULL) {
            err->code = KOM_CBOR_ERR_NOMEM;
            return KOM_CBOR_ERR_NOMEM;
        }
        const int rc = komCborCanonicalize((const uint8_t*)copy, size, mode, out, err);
        KOM_CBOR_FREE(copy);
        return rc;
    }
    const size_t saved_size = out->size;
    const int saved_depth = out->depth;
    const uint64_t saved_items = saved_depth > 0 ? out->open[saved_depth - 1].items : 0;
    KomCbor_Parse p;
    p.data = data;
    p.size = data == NULL ? 0 : size;
    p.pos = 0;
    p.mode = mode;
    p.out = out;
    p.err = err;
    int rc = komCbor_item(&p, 0);
    if (rc == KOM_CBOR_OK && p.pos != p.size) rc = komCbor_error(&p, KOM_CBOR_ERR_MALFORMED, p.pos);
    if (rc != KOM_CBOR_OK) {
        out->size = saved_size;
        out->depth = saved_depth;
        if (saved_depth > 0) out->open[saved_depth - 1].items = saved_items;
        if (out->error != KOM_CBOR_ERR_NOMEM) out->error = KOM_CBOR_OK;
    }
    return rc;
}

/* 只校验，不留输出 */
static inline int komCborValidate(const uint8_t* data, size_t size, int mode, KomCborError* err) {
    KomCborWriter w;
    komCborWriterInit(&w);
    const int rc = komCborCanonicalize(data, size, mode, &w, err);
    komCborWriterFree(&w);
    return rc;
}

/* 合约定且已是规范形返回 1，合约定但不是规范形返回 0，不合约定返回错误码 */
static inline int komCborIsCanonical(const uint8_t* data, size_t size, int mode, KomCborError* err) {
    KomCborWriter w;
    komCborWriterInit(&w);
    int rc = komCborCanonicalize(data, size, mode, &w, err);
    if (rc == KOM_CBOR_OK) rc = w.size == size && (size == 0 || memcmp(w.data, data, size) == 0) ? 1 : 0;
    komCborWriterFree(&w);
    return rc;
}

/* 把写好的内容就地换成规范形（容器都要已经关上） */
static inline int komCborWriterCanonicalize(KomCborWriter* w, int mode, KomCborError* err) {
    const int finish = komCborWriterFinish(w);
    if (finish != KOM_CBOR_OK) {
        if (err != NULL) {
            err->code = finish;
            err->offset = 0;
        }
        return finish;
    }
    KomCborWriter c;
    komCborWriterInit(&c);
    const int rc = komCborCanonicalize(w->data, w->size, mode, &c, err);
    if (rc != KOM_CBOR_OK) {
        komCborWriterFree(&c);
        return rc;
    }
    komCborWriterFree(w);
    *w = c;
    return KOM_CBOR_OK;
}

/* ================================================================ */
/* 读                                                                 */
/* ================================================================ */

/* 指向文档里的一个数据项。end 是整个文档的末尾，读取不会越过它。
 * 读取函数要求定长的文档（不定长的先规范化），不查 UTF-8 和键的唯一性（先校验或规范化）。 */
typedef struct KomCborCursor {
    const uint8_t* p;
    const uint8_t* end;
} KomCborCursor;

static inline KomCborCursor komCborCursorInit(const uint8_t* data, size_t size) {
    KomCborCursor c;
    c.p = data;
    c.end = data == NULL ? NULL : data + size;
    return c;
}

/* 读 q 处的头：主类型、附加信息、参数、头的字节数（浮点的头含全部内容） */
static inline int komCbor_peek(const uint8_t* q, const uint8_t* end, unsigned* major, unsigned* ai, uint64_t* v,
                               size_t* hlen) {
    if (q == NULL || q >= end) return KOM_CBOR_ERR_TRUNCATED;
    *major = (unsigned)(q[0] >> 5);
    *ai = q[0] & 31u;
    *v = 0;
    if (*ai < 24 || *ai == 31) {
        if (*ai < 24) *v = *ai;
        *hlen = 1;
        return KOM_CBOR_OK;
    }
    if (*ai > 27) return KOM_CBOR_ERR_MALFORMED;
    const size_t n = (size_t)1 << (*ai - 24);
    if ((size_t)(end - q) - 1 < n) return KOM_CBOR_ERR_TRUNCATED;
    uint64_t x = 0;
    for (size_t k = 1; k <= n; ++k) x = (x << 8) | q[k];
    *v = x;
    *hlen = 1 + n;
    return KOM_CBOR_OK;
}

static inline int komCborKind(KomCborCursor c) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    if (komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen) != KOM_CBOR_OK) return KOM_CBOR_KIND_INVALID;
    switch (major) {
    case 0:
    case 1:
        return ai == 31 ? KOM_CBOR_KIND_INVALID : KOM_CBOR_KIND_INT;
    case 2:
        return KOM_CBOR_KIND_BYTES;
    case 3:
        return KOM_CBOR_KIND_TEXT;
    case 4:
        return KOM_CBOR_KIND_ARRAY;
    case 5:
        return KOM_CBOR_KIND_MAP;
    case 6:
        if (ai == 31) return KOM_CBOR_KIND_INVALID;
        return v == 86 ? KOM_CBOR_KIND_VECTOR : v == 40 ? KOM_CBOR_KIND_MATRIX : KOM_CBOR_KIND_INVALID;
    default:
        if (ai == 20 || ai == 21) return KOM_CBOR_KIND_BOOL;
        if (ai == 22) return KOM_CBOR_KIND_NULL;
        if (ai >= 25 && ai <= 27) return KOM_CBOR_KIND_FLOAT;
        return KOM_CBOR_KIND_INVALID;
    }
}

static inline int komCborGetBool(KomCborCursor c, int* value) {
    if (c.p == NULL || c.p >= c.end) return KOM_CBOR_ERR_TRUNCATED;
    if (c.p[0] != 0xf4 && c.p[0] != 0xf5) return KOM_CBOR_ERR_TYPE;
    *value = c.p[0] == 0xf5;
    return KOM_CBOR_OK;
}

static inline int komCborGetInt(KomCborCursor c, int64_t* value) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    const int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major > 1) return KOM_CBOR_ERR_TYPE;
    if (ai == 31) return KOM_CBOR_ERR_MALFORMED;
    if (v > (uint64_t)INT64_MAX) return KOM_CBOR_ERR_INT_RANGE;
    *value = major == 0 ? (int64_t)v : -1 - (int64_t)v;
    return KOM_CBOR_OK;
}

/* 只认浮点（int 与 double 是不同的值） */
static inline int komCborGetFloat(KomCborCursor c, double* value) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    const int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 7 || ai < 25 || ai > 27) return KOM_CBOR_ERR_TYPE;
    *value = ai == 25 ? komCbor_halfToDouble((uint16_t)v) : ai == 26 ? komCbor_floatToDouble((uint32_t)v) : komCbor_double(v);
    return KOM_CBOR_OK;
}

/* 整数或浮点，都按 double 给出（整数超出 2^53 时会舍入） */
static inline int komCborGetNumber(KomCborCursor c, double* value) {
    int64_t i;
    const int rc = komCborGetInt(c, &i);
    if (rc == KOM_CBOR_OK) {
        *value = (double)i;
        return KOM_CBOR_OK;
    }
    if (rc != KOM_CBOR_ERR_TYPE) return rc;
    return komCborGetFloat(c, value);
}

/* 定长字节串或文本的内容 */
static inline int komCbor_string(KomCborCursor c, unsigned want, const uint8_t** data, size_t* n) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    const int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != want) return KOM_CBOR_ERR_TYPE;
    if (ai == 31) return KOM_CBOR_ERR_INDEFINITE;
    if (v > (uint64_t)(c.end - c.p - (ptrdiff_t)hlen)) return KOM_CBOR_ERR_TRUNCATED;
    *data = c.p + hlen;
    *n = (size_t)v;
    return KOM_CBOR_OK;
}

/* 文本：*text 指向文档内部，不以 NUL 结尾 */
static inline int komCborGetText(KomCborCursor c, const char** text, size_t* n) {
    const uint8_t* d = NULL;
    const int rc = komCbor_string(c, 3, &d, n);
    if (rc == KOM_CBOR_OK) *text = (const char*)d;
    return rc;
}

/* 文本复制到 buf，带结尾 NUL；放不下返回 KOM_CBOR_ERR_RANGE */
static inline int komCborCopyText(KomCborCursor c, char* buf, size_t capacity) {
    const char* t = NULL;
    size_t n = 0;
    const int rc = komCborGetText(c, &t, &n);
    if (rc != KOM_CBOR_OK) return rc;
    if (n >= capacity) return KOM_CBOR_ERR_RANGE;
    if (n > 0) memcpy(buf, t, n);
    buf[n] = '\0';
    return KOM_CBOR_OK;
}

static inline int komCborGetBytes(KomCborCursor c, const uint8_t** data, size_t* n) {
    return komCbor_string(c, 2, data, n);
}

/* tag 86：内容的起点和元素个数 */
static inline int komCbor_vectorData(KomCborCursor c, const uint8_t** data, size_t* count) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 6 || ai == 31 || v != 86) return KOM_CBOR_ERR_TYPE;
    KomCborCursor body;
    body.p = c.p + hlen;
    body.end = c.end;
    size_t n = 0;
    rc = komCbor_string(body, 2, data, &n);
    if (rc == KOM_CBOR_ERR_TYPE) return KOM_CBOR_ERR_TAG;
    if (rc != KOM_CBOR_OK) return rc;
    if (n % 8 != 0) return KOM_CBOR_ERR_TAG;
    *count = n / 8;
    return KOM_CBOR_OK;
}

static inline double komCbor_loadLE(const uint8_t* q) {
    uint64_t b = 0;
    for (int k = 7; k >= 0; --k) b = (b << 8) | q[k];
    return komCbor_double(b);
}

/* 跳过 c 处的一个数据项（含嵌套的内容），*next 指向它后面 */
static inline int komCborNext(KomCborCursor c, KomCborCursor* next) {
    const uint8_t* q = c.p;
    uint64_t pending = 1;
    while (pending > 0) {
        unsigned major, ai;
        uint64_t v;
        size_t hlen;
        const int rc = komCbor_peek(q, c.end, &major, &ai, &v, &hlen);
        if (rc != KOM_CBOR_OK) return rc;
        if (ai == 31) return major >= 2 && major <= 5 ? KOM_CBOR_ERR_INDEFINITE : KOM_CBOR_ERR_MALFORMED;
        q += hlen;
        --pending;
        const size_t left = (size_t)(c.end - q);
        /* 还没读的每一项至少占一个字节：待读项数始终不超过剩下的字节数，pending 因此不会回绕。
         * room 是给待读项各留一个字节以后还空着的字节数，新声明的内容只能放在这里面 */
        if (pending > left) return KOM_CBOR_ERR_TRUNCATED;
        const uint64_t room = (uint64_t)left - pending;
        switch (major) {
        case 2:
        case 3:
            if (v > room) return KOM_CBOR_ERR_TRUNCATED;
            q += (size_t)v;
            break;
        case 4:
            if (v > room) return KOM_CBOR_ERR_TRUNCATED;
            pending += v;
            break;
        case 5:
            if (v > room / 2) return KOM_CBOR_ERR_TRUNCATED;
            pending += 2 * v;
            break;
        case 6:
            if (room < 1) return KOM_CBOR_ERR_TRUNCATED;
            pending += 1;
            break;
        default:
            break;
        }
    }
    next->p = q;
    next->end = c.end;
    return KOM_CBOR_OK;
}

static inline int komCborMatrixShape(KomCborCursor c, size_t* rows, size_t* cols);

/* 元素个数：数组的元素、映射的键值对、字节串和文本的字节数、tag 86 的 double 个数、
 * tag 40 的行数乘列数。只读头部声明的个数，不保证后面的内容完整：外来数据先用
 * komCborValidate 或 komCborCanonicalize 校验 */
static inline int komCborLength(KomCborCursor c, size_t* n) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    const int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    switch (major) {
    case 2:
    case 3:
    case 4:
    case 5:
        if (ai == 31) return KOM_CBOR_ERR_INDEFINITE;
        if (v > SIZE_MAX) return KOM_CBOR_ERR_RANGE;
        *n = (size_t)v;
        return KOM_CBOR_OK;
    case 6: {
        if (ai != 31 && v == 86) {
            const uint8_t* d = NULL;
            return komCbor_vectorData(c, &d, n);
        }
        if (ai != 31 && v == 40) {
            size_t rows = 0, cols = 0;
            const int r2 = komCborMatrixShape(c, &rows, &cols);
            if (r2 == KOM_CBOR_OK) *n = rows * cols;
            return r2;
        }
        return KOM_CBOR_ERR_TYPE;
    }
    default:
        return KOM_CBOR_ERR_TYPE;
    }
}

/* 数组或映射的第一个子项（映射的子项是键、值交替）。空容器返回 KOM_CBOR_ERR_NOT_FOUND */
static inline int komCborFirst(KomCborCursor c, KomCborCursor* child) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    const int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 4 && major != 5) return KOM_CBOR_ERR_TYPE;
    if (ai == 31) return KOM_CBOR_ERR_INDEFINITE;
    if (v == 0) return KOM_CBOR_ERR_NOT_FOUND;
    if (c.p + hlen >= c.end) return KOM_CBOR_ERR_TRUNCATED;
    child->p = c.p + hlen;
    child->end = c.end;
    return KOM_CBOR_OK;
}

/* 在映射里按键（UTF-8，NUL 结尾）查值。只在这个映射里局部地找：跳过非文本键，有重复键时取第一个，
 * 找到了不代表整个文档合约定。外来数据先用 komCborValidate 或 komCborCanonicalize 校验 */
static inline int komCborMapGet(KomCborCursor map, const char* key, KomCborCursor* value) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    int rc = komCbor_peek(map.p, map.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 5) return KOM_CBOR_ERR_TYPE;
    if (ai == 31) return KOM_CBOR_ERR_INDEFINITE;
    const size_t key_len = strlen(key);
    KomCborCursor it;
    it.p = map.p + hlen;
    it.end = map.end;
    for (uint64_t k = 0; k < v; ++k) {
        const char* t = NULL;
        size_t n = 0;
        rc = komCborGetText(it, &t, &n);
        if (rc != KOM_CBOR_OK && rc != KOM_CBOR_ERR_TYPE) return rc;
        KomCborCursor val;
        rc = komCborNext(it, &val);
        if (rc != KOM_CBOR_OK) return rc;
        if (t != NULL && n == key_len && memcmp(t, key, n) == 0) {
            if (val.p >= val.end) return KOM_CBOR_ERR_TRUNCATED;
            *value = val;
            return KOM_CBOR_OK;
        }
        rc = komCborNext(val, &it);
        if (rc != KOM_CBOR_OK) return rc;
    }
    return KOM_CBOR_ERR_NOT_FOUND;
}

/* tag 86 的第 i 个 double */
static inline int komCborVectorGet(KomCborCursor c, size_t i, double* value) {
    const uint8_t* d = NULL;
    size_t n = 0;
    const int rc = komCbor_vectorData(c, &d, &n);
    if (rc != KOM_CBOR_OK) return rc;
    if (i >= n) return KOM_CBOR_ERR_RANGE;
    *value = komCbor_loadLE(d + 8 * i);
    return KOM_CBOR_OK;
}

/* tag 40：行数、列数和元素（tag 86）的位置 */
static inline int komCbor_matrix(KomCborCursor c, size_t* rows, size_t* cols, const uint8_t** data) {
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    int rc = komCbor_peek(c.p, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 6 || ai == 31 || v != 40) return KOM_CBOR_ERR_TYPE;
    const uint8_t* q = c.p + hlen;
    rc = komCbor_peek(q, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 4 || ai == 31 || v != 2) return ai == 31 ? KOM_CBOR_ERR_INDEFINITE : KOM_CBOR_ERR_TAG;
    q += hlen;
    rc = komCbor_peek(q, c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return rc;
    if (major != 4 || ai == 31 || v != 2) return ai == 31 ? KOM_CBOR_ERR_INDEFINITE : KOM_CBOR_ERR_TAG;
    q += hlen;
    uint64_t dims[2];
    for (int k = 0; k < 2; ++k) {
        rc = komCbor_peek(q, c.end, &major, &ai, &v, &hlen);
        if (rc != KOM_CBOR_OK) return rc;
        if (major != 0 || ai == 31 || v == 0 || v > SIZE_MAX) return KOM_CBOR_ERR_TAG;
        dims[k] = v;
        q += hlen;
    }
    KomCborCursor body;
    body.p = q;
    body.end = c.end;
    size_t n = 0;
    rc = komCbor_vectorData(body, data, &n);
    if (rc == KOM_CBOR_ERR_TYPE) return KOM_CBOR_ERR_TAG;
    if (rc != KOM_CBOR_OK) return rc;
    if (dims[0] > (uint64_t)SIZE_MAX / dims[1] || dims[0] * dims[1] != (uint64_t)n) return KOM_CBOR_ERR_TAG;
    *rows = (size_t)dims[0];
    *cols = (size_t)dims[1];
    return KOM_CBOR_OK;
}

static inline int komCborMatrixShape(KomCborCursor c, size_t* rows, size_t* cols) {
    const uint8_t* d = NULL;
    return komCbor_matrix(c, rows, cols, &d);
}

/* tag 40 的第 row 行第 col 列（行优先） */
static inline int komCborMatrixGet(KomCborCursor c, size_t row, size_t col, double* value) {
    const uint8_t* d = NULL;
    size_t rows = 0, cols = 0;
    const int rc = komCbor_matrix(c, &rows, &cols, &d);
    if (rc != KOM_CBOR_OK) return rc;
    if (row >= rows || col >= cols) return KOM_CBOR_ERR_RANGE;
    *value = komCbor_loadLE(d + 8 * (row * cols + col));
    return KOM_CBOR_OK;
}

/* ================================================================ */
/* JSON 视图                                                          */
/* ================================================================ */

/* 读回来还是同一个 double 的最短写法，定点和科学记数取短的，一样长取定点
 * （与 C++17 std::to_chars 不带格式参数时一样），例如 350、0.1、1e+05、1e-12、5e-324、-0。
 * v 必须是有限值。buf 至少 400 字节（最长的是 -5e-324 的定点写法，328 字节）。 */
static inline void komCbor_formatDouble(double v, char* buf) {
    char e[40];
    int prec = 1;
    for (; prec <= 17; ++prec) {
        snprintf(e, sizeof e, "%.*e", prec - 1, v);
        if (strtod(e, NULL) == v) break;
    }
    if (prec > 17) snprintf(e, sizeof e, "%.16e", v);
    /* e 形如 -d.ddde+XX */
    const char* s = e;
    const int neg = *s == '-';
    if (neg) ++s;
    char digits[24];
    int nd = 0;
    while (*s != '\0' && *s != 'e' && nd < 20) {
        if (*s >= '0' && *s <= '9') digits[nd++] = *s;
        ++s;
    }
    int exp10 = 0;
    if (*s == 'e') exp10 = atoi(s + 1);
    while (nd > 1 && digits[nd - 1] == '0') --nd;
    /* 定点 */
    char fixed[400];
    int nf = 0;
    if (neg) fixed[nf++] = '-';
    if (exp10 >= 0) {
        for (int k = 0; k <= exp10; ++k) fixed[nf++] = k < nd ? digits[k] : '0';
        if (nd > exp10 + 1) {
            fixed[nf++] = '.';
            for (int k = exp10 + 1; k < nd; ++k) fixed[nf++] = digits[k];
        }
    } else {
        fixed[nf++] = '0';
        fixed[nf++] = '.';
        for (int k = 0; k < -exp10 - 1; ++k) fixed[nf++] = '0';
        for (int k = 0; k < nd; ++k) fixed[nf++] = digits[k];
    }
    fixed[nf] = '\0';
    /* 科学记数：指数至少两位 */
    char sci[40];
    int ns = 0;
    if (neg) sci[ns++] = '-';
    sci[ns++] = digits[0];
    if (nd > 1) {
        sci[ns++] = '.';
        for (int k = 1; k < nd; ++k) sci[ns++] = digits[k];
    }
    ns += snprintf(sci + ns, sizeof sci - (size_t)ns, "e%c%02d", exp10 < 0 ? '-' : '+', exp10 < 0 ? -exp10 : exp10);
    if (nf <= ns) {
        memcpy(buf, fixed, (size_t)nf + 1);
    } else {
        memcpy(buf, sci, (size_t)ns + 1);
    }
}

static inline void komCbor_jsonText(KomCborWriter* w, const char* s) {
    komCbor_raw(w, s, strlen(s));
}

/* double：有限值写数，NaN 和 ±Inf 写字符串 */
static inline void komCbor_jsonDouble(KomCborWriter* w, double v) {
    const uint64_t b = komCbor_bits(v);
    if ((b & 0x7ff0000000000000ull) == 0x7ff0000000000000ull) {
        if (b & 0x000fffffffffffffull) {
            komCbor_jsonText(w, "\"NaN\"");
        } else {
            komCbor_jsonText(w, (b >> 63) ? "\"-Infinity\"" : "\"Infinity\"");
        }
        return;
    }
    char buf[400];
    komCbor_formatDouble(v, buf);
    komCbor_jsonText(w, buf);
}

static inline void komCbor_jsonString(KomCborWriter* w, const uint8_t* s, size_t n) {
    static const char hex[] = "0123456789abcdef";
    komCbor_raw(w, "\"", 1);
    size_t run = 0; /* 不用转义的一段 */
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = s[i];
        const char* esc = NULL;
        char u[7];
        switch (c) {
        case '"':
            esc = "\\\"";
            break;
        case '\\':
            esc = "\\\\";
            break;
        case '\b':
            esc = "\\b";
            break;
        case '\f':
            esc = "\\f";
            break;
        case '\n':
            esc = "\\n";
            break;
        case '\r':
            esc = "\\r";
            break;
        case '\t':
            esc = "\\t";
            break;
        default:
            if (c < 0x20) {
                u[0] = '\\';
                u[1] = 'u';
                u[2] = '0';
                u[3] = '0';
                u[4] = hex[c >> 4];
                u[5] = hex[c & 15];
                u[6] = '\0';
                esc = u;
            }
            break;
        }
        if (esc == NULL) {
            ++run;
            continue;
        }
        komCbor_raw(w, s + i - run, run);
        run = 0;
        komCbor_jsonText(w, esc);
    }
    komCbor_raw(w, s + n - run, run);
    komCbor_raw(w, "\"", 1);
}

/* 字节串：base64url，不带填充（RFC 8949 §6.1、RFC 4648 §5） */
static inline void komCbor_jsonBase64url(KomCborWriter* w, const uint8_t* s, size_t n) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    komCbor_raw(w, "\"", 1);
    size_t i = 0;
    for (; i + 3 <= n; i += 3) {
        const uint32_t x = ((uint32_t)s[i] << 16) | ((uint32_t)s[i + 1] << 8) | s[i + 2];
        const char q[4] = {a[(x >> 18) & 63], a[(x >> 12) & 63], a[(x >> 6) & 63], a[x & 63]};
        komCbor_raw(w, q, 4);
    }
    if (n - i == 1) {
        const uint32_t x = (uint32_t)s[i] << 16;
        const char q[2] = {a[(x >> 18) & 63], a[(x >> 12) & 63]};
        komCbor_raw(w, q, 2);
    } else if (n - i == 2) {
        const uint32_t x = ((uint32_t)s[i] << 16) | ((uint32_t)s[i + 1] << 8);
        const char q[3] = {a[(x >> 18) & 63], a[(x >> 12) & 63], a[(x >> 6) & 63]};
        komCbor_raw(w, q, 3);
    }
    komCbor_raw(w, "\"", 1);
}

typedef struct KomCbor_Json {
    KomCborCursor c; /* 当前位置 */
    const uint8_t* begin;
    KomCborWriter* out;
    KomCborError* err;
} KomCbor_Json;

static inline int komCbor_jsonFail(KomCbor_Json* j, int code, const uint8_t* at) {
    if (j->err->code == KOM_CBOR_OK) {
        j->err->code = code;
        j->err->offset = at != NULL && j->begin != NULL ? (size_t)(at - j->begin) : 0;
    }
    return code;
}

static inline int komCbor_json(KomCbor_Json* j, int depth) {
    KomCborWriter* w = j->out;
    const uint8_t* at = j->c.p;
    unsigned major, ai;
    uint64_t v;
    size_t hlen;
    int rc = komCbor_peek(at, j->c.end, &major, &ai, &v, &hlen);
    if (rc != KOM_CBOR_OK) return komCbor_jsonFail(j, rc, at);
    if (ai == 31) return komCbor_jsonFail(j, major >= 2 && major <= 5 ? KOM_CBOR_ERR_INDEFINITE : KOM_CBOR_ERR_MALFORMED, at);
    if ((major == 4 || major == 5) && depth + 1 > KOM_CBOR_MAX_DEPTH) {
        return komCbor_jsonFail(j, KOM_CBOR_ERR_DEPTH, at);
    }
    switch (major) {
    case 0:
    case 1: {
        if (v > (uint64_t)INT64_MAX) return komCbor_jsonFail(j, KOM_CBOR_ERR_INT_RANGE, at);
        const int64_t i = major == 0 ? (int64_t)v : -1 - (int64_t)v;
        char buf[32];
        const int64_t kSafe = 9007199254740991LL; /* 2^53 - 1 */
        if (i >= -kSafe && i <= kSafe) {
            snprintf(buf, sizeof buf, "%lld", (long long)i);
        } else {
            snprintf(buf, sizeof buf, "\"%lld\"", (long long)i);
        }
        komCbor_jsonText(w, buf);
        j->c.p += hlen;
        break;
    }
    case 2:
    case 3: {
        const uint8_t* d = NULL;
        size_t n = 0;
        rc = komCbor_string(j->c, major, &d, &n);
        if (rc != KOM_CBOR_OK) return komCbor_jsonFail(j, rc, at);
        if (major == 3) {
            if (!komCbor_utf8Valid(d, n)) return komCbor_jsonFail(j, KOM_CBOR_ERR_UTF8, at);
            komCbor_jsonString(w, d, n);
        } else {
            komCbor_jsonBase64url(w, d, n);
        }
        j->c.p = d + n;
        break;
    }
    case 4:
    case 5: {
        komCbor_raw(w, major == 4 ? "[" : "{", 1);
        j->c.p += hlen;
        const uint64_t items = major == 4 ? v : 2 * v;
        if (major == 5 && v > (uint64_t)(j->c.end - j->c.p) / 2) return komCbor_jsonFail(j, KOM_CBOR_ERR_TRUNCATED, at);
        for (uint64_t k = 0; k < items; ++k) {
            if (k > 0) komCbor_raw(w, (major == 5 && (k % 2) == 1) ? ":" : ",", 1);
            if (major == 5 && (k % 2) == 0) {
                unsigned km, kai;
                uint64_t kv;
                size_t kh;
                rc = komCbor_peek(j->c.p, j->c.end, &km, &kai, &kv, &kh);
                if (rc != KOM_CBOR_OK) return komCbor_jsonFail(j, rc, j->c.p);
                if (km != 3) return komCbor_jsonFail(j, KOM_CBOR_ERR_KEY_TYPE, j->c.p);
            }
            rc = komCbor_json(j, depth + 1);
            if (rc != KOM_CBOR_OK) return rc;
        }
        komCbor_raw(w, major == 4 ? "]" : "}", 1);
        break;
    }
    case 6: {
        if (v == 86) {
            const uint8_t* d = NULL;
            size_t n = 0;
            rc = komCbor_vectorData(j->c, &d, &n);
            if (rc != KOM_CBOR_OK) return komCbor_jsonFail(j, rc, at);
            komCbor_raw(w, "[", 1);
            for (size_t k = 0; k < n; ++k) {
                if (k > 0) komCbor_raw(w, ",", 1);
                komCbor_jsonDouble(w, komCbor_loadLE(d + 8 * k));
            }
            komCbor_raw(w, "]", 1);
            j->c.p = d + 8 * n;
        } else if (v == 40) {
            const uint8_t* d = NULL;
            size_t rows = 0, cols = 0;
            rc = komCbor_matrix(j->c, &rows, &cols, &d);
            if (rc != KOM_CBOR_OK) return komCbor_jsonFail(j, rc, at);
            komCbor_raw(w, "[", 1);
            for (size_t r = 0; r < rows; ++r) {
                komCbor_raw(w, r > 0 ? ",[" : "[", r > 0 ? 2 : 1);
                for (size_t k = 0; k < cols; ++k) {
                    if (k > 0) komCbor_raw(w, ",", 1);
                    komCbor_jsonDouble(w, komCbor_loadLE(d + 8 * (r * cols + k)));
                }
                komCbor_raw(w, "]", 1);
            }
            komCbor_raw(w, "]", 1);
            j->c.p = d + 8 * rows * cols;
        } else {
            return komCbor_jsonFail(j, KOM_CBOR_ERR_TAG, at);
        }
        break;
    }
    default:
        if (ai == 20 || ai == 21) {
            komCbor_jsonText(w, ai == 21 ? "true" : "false");
        } else if (ai == 22) {
            komCbor_jsonText(w, "null");
        } else if (ai >= 25 && ai <= 27) {
            komCbor_jsonDouble(w, ai == 25 ? komCbor_halfToDouble((uint16_t)v)
                                  : ai == 26 ? komCbor_floatToDouble((uint32_t)v)
                                             : komCbor_double(v));
        } else {
            return komCbor_jsonFail(j, ai == 24 && v < 32 ? KOM_CBOR_ERR_MALFORMED : ai > 27 ? KOM_CBOR_ERR_MALFORMED : KOM_CBOR_ERR_SIMPLE, at);
        }
        j->c.p += hlen;
        break;
    }
    if (w->error != KOM_CBOR_OK) return komCbor_jsonFail(j, w->error, at);
    return KOM_CBOR_OK;
}

/* CBOR 转成给人看的 JSON，追加到 out，结尾补一个 NUL（不算在 out->size 里）。
 * 要求定长的文档（先规范化）。字节串写 base64url 不带填充；NaN、±Inf 写 "NaN"、"Infinity"、
 * "-Infinity"；超出 ±(2^53-1) 的整数写成字符串；tag 86 展开成数组，tag 40 展开成按行的嵌套数组。
 * JSON 不能区分 int 与 double、字节串与文本、数组与 tag 86，转回 CBOR 要按字段类型（D96）。
 * 失败时 out 恢复成调用前的内容。data 可以指向 out 自己的缓冲区（先复制一份）。 */
static inline int komCborToJson(const uint8_t* data, size_t size, KomCborWriter* out, KomCborError* err) {
    KomCborError local;
    if (err == NULL) err = &local;
    err->code = KOM_CBOR_OK;
    err->offset = 0;
    if (out->error != KOM_CBOR_OK) {
        err->code = out->error;
        return out->error;
    }
    if (komCbor_aliases(out, data, size)) {
        void* copy = komCbor_dup(out, data, size);
        if (copy == NULL) {
            err->code = KOM_CBOR_ERR_NOMEM;
            return KOM_CBOR_ERR_NOMEM;
        }
        const int rc = komCborToJson((const uint8_t*)copy, size, out, err);
        KOM_CBOR_FREE(copy);
        return rc;
    }
    const size_t saved = out->size;
    KomCbor_Json j;
    j.c = komCborCursorInit(data, size);
    j.begin = data;
    j.out = out;
    j.err = err;
    int rc = komCbor_json(&j, 0);
    if (rc == KOM_CBOR_OK && j.c.p != j.c.end) rc = komCbor_jsonFail(&j, KOM_CBOR_ERR_MALFORMED, j.c.p);
    if (rc == KOM_CBOR_OK && komCbor_reserve(out, 0)) {
        out->data[out->size] = '\0';
        return KOM_CBOR_OK;
    }
    if (rc == KOM_CBOR_OK) rc = komCbor_jsonFail(&j, out->error, j.c.p);
    out->size = saved;
    if (out->error != KOM_CBOR_ERR_NOMEM) out->error = KOM_CBOR_OK;
    if (out->data != NULL) out->data[out->size] = '\0';
    return rc;
}

#ifdef __cplusplus
}
#endif

#endif /* KOM_CBOR_H */
