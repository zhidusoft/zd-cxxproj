/* ***************************************************************
 *  kom_tables.h   函数表的统一核对（KOM SDK；T261218-01 第 2 轮评审）
 *  -------------------------------------------------------------
 *  不变量 1（sdk/kom/README.md"两条不变量"）：跨模块边界拿到的每一张函数表，在读它的任何函数指针
 *  之前，都经 komCheckTable() 核对。
 *
 *    表             谁拿到它                         在哪儿核对
 *    KomModuleApi   平台（komcheck、host_demo）       komGetModule 返回之后
 *    KomProblemApi  平台（komcheck、host_demo）       buildProblem 返回 KOM_OK 之后
 *    KomHostApi     模型（heater）                    createModel 一进来
 *    KomThermoApi   模型（heater）；komcheck 用       acquireThermo 返回 KOM_OK 之后；
 *                   testthermo 的表时也核对          komcheck 建热力学槽时
 *
 *  核对的内容四类表一样（kom 规范 2.1–2.3），按这个顺序，第一处不合规就返回：
 *    1. 表指针不为 NULL；
 *    2. abi_version 兼容：rc 期间（KOM_ABI_MAJOR 为 0）完全一致，定稿以后大版本相同；
 *    3. struct_size 不小于读的一方这个版本的整张表（sizeof）。没过这一步不读后面的字段：
 *       表可能真的只有那么长；
 *    4. 必备函数都不为 NULL（规范 2.3 的表：模块表 7 个、方程组表 10 个、宿主表 4 个、热力学表 5 个）；
 *    5. 成组的可选函数要么都有、要么都没有（方程组表的目标函数三个、Hessian 两个）。report 单独可选。
 *  不合规就不用这张表：不调用它的任何函数。唯一的例外是方程组表：komProblemDestroyUsable() 为真时
 *  可以经它调用 destroy，把已经建出的方程组销毁。模型拿到不合规的热力学表时，经已经核对过的宿主表
 *  归还句柄。
 *
 *  C11 / C++17，只有头文件，全部 static inline，只依赖 kom/kom_model.h。
 * *************************************************************** */
#ifndef KOM_TABLES_H
#define KOM_TABLES_H

#include <stddef.h>
#include <stdint.h>

#include "kom/kom_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KomTableKind {
    KOM_TABLE_MODULE = 0,  /* KomModuleApi */
    KOM_TABLE_PROBLEM = 1, /* KomProblemApi */
    KOM_TABLE_HOST = 2,    /* KomHostApi */
    KOM_TABLE_THERMO = 3   /* KomThermoApi */
} KomTableKind;

typedef enum KomTableDefect {
    KOM_TABLE_COMPLIANT = 0,
    KOM_TABLE_NULL = 1,         /* 表指针为 NULL */
    KOM_TABLE_VERSION = 2,      /* abi_version 不兼容 */
    KOM_TABLE_SIZE = 3,         /* struct_size 小于整张表 */
    KOM_TABLE_MISSING = 4,      /* 必备函数为 NULL */
    KOM_TABLE_PARTIAL_GROUP = 5 /* 成组的可选函数只有一部分 */
} KomTableDefect;

typedef struct KomTableCheck {
    KomTableDefect defect;
    /* 不合规的字段："abi_version"、"struct_size"、函数名，或成组的几个名字用 "/" 连起来；
     * 合规或表为 NULL 时为 "" */
    const char* field;
    /* PARTIAL_GROUP 时给了的那一个（Hessian 组）；目标函数组和其它情况为 "" */
    const char* detail;
    uint32_t value;    /* VERSION、SIZE 时：表里的值 */
    uint32_t expected; /* VERSION 时：读的一方的 KOM_ABI_VERSION；SIZE 时：读的一方的 sizeof */
} KomTableCheck;

/* 读的一方（编译时的 KOM_ABI_VERSION）能不能用这个版本的表（规范 2.1、2.2） */
static inline int komAbiCompatible(uint32_t version) {
#if KOM_ABI_MAJOR == 0
    return version == KOM_ABI_VERSION;
#else
    return (version >> 16) == KOM_ABI_MAJOR;
#endif
}

static inline KomTableCheck komTableResult_(KomTableDefect defect, const char* field, const char* detail,
                                            uint32_t value, uint32_t expected) {
    KomTableCheck c;
    c.defect = defect;
    c.field = field;
    c.detail = detail;
    c.value = value;
    c.expected = expected;
    return c;
}

/* 第 2、3 步：版本和大小 */
static inline KomTableCheck komTableHead_(uint32_t abi_version, uint32_t struct_size, size_t full_size) {
    if (!komAbiCompatible(abi_version)) {
        return komTableResult_(KOM_TABLE_VERSION, "abi_version", "", abi_version, KOM_ABI_VERSION);
    }
    if (struct_size < full_size) {
        return komTableResult_(KOM_TABLE_SIZE, "struct_size", "", struct_size, (uint32_t)full_size);
    }
    return komTableResult_(KOM_TABLE_COMPLIANT, "", "", 0u, 0u);
}

typedef struct KomTableEntry_ {
    const char* name;
    int present;
} KomTableEntry_;

/* 第 4 步：必备函数 */
static inline KomTableCheck komTableRequired_(const KomTableEntry_* entries, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i) {
        if (!entries[i].present) return komTableResult_(KOM_TABLE_MISSING, entries[i].name, "", 0u, 0u);
    }
    return komTableResult_(KOM_TABLE_COMPLIANT, "", "", 0u, 0u);
}

static inline KomTableCheck komCheckModuleApi_(const KomModuleApi* t) {
    KomTableCheck c = komTableHead_(t->abi_version, t->struct_size, sizeof(KomModuleApi));
    if (c.defect != KOM_TABLE_COMPLIANT) return c;
    {
        const KomTableEntry_ required[] = {
            {"moduleInfo", t->moduleInfo != NULL}, {"createModel", t->createModel != NULL},
            {"destroyModel", t->destroyModel != NULL}, {"describe", t->describe != NULL},
            {"configure", t->configure != NULL}, {"buildProblem", t->buildProblem != NULL},
            {"modelLastError", t->modelLastError != NULL},
        };
        return komTableRequired_(required, sizeof required / sizeof required[0]);
    }
}

static inline KomTableCheck komCheckProblemApi_(const KomProblemApi* t) {
    KomTableCheck c = komTableHead_(t->abi_version, t->struct_size, sizeof(KomProblemApi));
    if (c.defect != KOM_TABLE_COMPLIANT) return c;
    {
        const KomTableEntry_ required[] = {
            {"destroy", t->destroy != NULL}, {"variables", t->variables != NULL},
            {"constraints", t->constraints != NULL}, {"ports", t->ports != NULL},
            {"jacobianStructure", t->jacobianStructure != NULL}, {"setX", t->setX != NULL},
            {"evalConstraints", t->evalConstraints != NULL}, {"evalJacobian", t->evalJacobian != NULL},
            {"estimate", t->estimate != NULL}, {"lastError", t->lastError != NULL},
        };
        const int objective = (t->objectiveGradientStructure != NULL) + (t->evalObjective != NULL) +
                              (t->evalObjectiveGradient != NULL);
        c = komTableRequired_(required, sizeof required / sizeof required[0]);
        if (c.defect != KOM_TABLE_COMPLIANT) return c;
        /* 第 5 步：成组的可选函数 */
        if ((t->hessianStructure == NULL) != (t->evalHessian == NULL)) {
            return komTableResult_(KOM_TABLE_PARTIAL_GROUP, "hessianStructure/evalHessian",
                                   t->hessianStructure != NULL ? "hessianStructure" : "evalHessian", 0u, 0u);
        }
        if (objective != 0 && objective != 3) {
            return komTableResult_(KOM_TABLE_PARTIAL_GROUP,
                                   "objectiveGradientStructure/evalObjective/evalObjectiveGradient", "", 0u, 0u);
        }
        return c;
    }
}

static inline KomTableCheck komCheckHostApi_(const KomHostApi* t) {
    KomTableCheck c = komTableHead_(t->abi_version, t->struct_size, sizeof(KomHostApi));
    if (c.defect != KOM_TABLE_COMPLIANT) return c;
    {
        const KomTableEntry_ required[] = {
            {"log", t->log != NULL},
            {"isCancelled", t->isCancelled != NULL},
            {"acquireThermo", t->acquireThermo != NULL},
            {"releaseThermo", t->releaseThermo != NULL},
        };
        return komTableRequired_(required, sizeof required / sizeof required[0]);
    }
}

static inline KomTableCheck komCheckThermoApi_(const KomThermoApi* t) {
    KomTableCheck c = komTableHead_(t->abi_version, t->struct_size, sizeof(KomThermoApi));
    if (c.defect != KOM_TABLE_COMPLIANT) return c;
    {
        const KomTableEntry_ required[] = {
            {"componentCount", t->componentCount != NULL},
            {"describe", t->describe != NULL},
            {"phaseProperties", t->phaseProperties != NULL},
            {"lnFugacityCoefficients", t->lnFugacityCoefficients != NULL},
            {"flash", t->flash != NULL},
        };
        return komTableRequired_(required, sizeof required / sizeof required[0]);
    }
}

/* 核对一张函数表。table 指向 kind 对应的结构（可以为 NULL）。合规时 defect 为 KOM_TABLE_COMPLIANT */
static inline KomTableCheck komCheckTable(KomTableKind kind, const void* table) {
    if (table == NULL) return komTableResult_(KOM_TABLE_NULL, "", "", 0u, 0u);
    switch (kind) {
    case KOM_TABLE_MODULE:
        return komCheckModuleApi_((const KomModuleApi*)table);
    case KOM_TABLE_PROBLEM:
        return komCheckProblemApi_((const KomProblemApi*)table);
    case KOM_TABLE_HOST:
        return komCheckHostApi_((const KomHostApi*)table);
    case KOM_TABLE_THERMO:
        return komCheckThermoApi_((const KomThermoApi*)table);
    }
    return komTableResult_(KOM_TABLE_NULL, "", "", 0u, 0u); /* kind 不是上面四种 */
}

/* 方程组表不合规时 destroy 还能不能安全调用：表不为 NULL、版本兼容、struct_size 盖得住 destroy、
 * destroy 不为 NULL */
static inline int komProblemDestroyUsable(const KomProblemApi* t) {
    return t != NULL && komAbiCompatible(t->abi_version) &&
           t->struct_size >= offsetof(KomProblemApi, destroy) + sizeof(t->destroy) && t->destroy != NULL;
}

static inline const char* komTableKindName(KomTableKind kind) {
    switch (kind) {
    case KOM_TABLE_MODULE:
        return "KomModuleApi";
    case KOM_TABLE_PROBLEM:
        return "KomProblemApi";
    case KOM_TABLE_HOST:
        return "KomHostApi";
    case KOM_TABLE_THERMO:
        return "KomThermoApi";
    }
    return "?";
}

/* 不合规种类的英文说明，给日志和错误信息用 */
static inline const char* komTableDefectText(KomTableDefect defect) {
    switch (defect) {
    case KOM_TABLE_COMPLIANT:
        return "compliant";
    case KOM_TABLE_NULL:
        return "the table is NULL";
    case KOM_TABLE_VERSION:
        return "abi_version is not compatible";
    case KOM_TABLE_SIZE:
        return "struct_size does not cover the whole table";
    case KOM_TABLE_MISSING:
        return "a required function is NULL";
    case KOM_TABLE_PARTIAL_GROUP:
        return "only part of an optional group is set";
    }
    return "?";
}

#ifdef __cplusplus
}
#endif

#endif /* KOM_TABLES_H */
