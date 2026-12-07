#pragma once
#ifndef DISALLOW_COPY_AND_ASSIGN
#define DISALLOW_COPY_AND_ASSIGN(TypeName) \
    TypeName(const TypeName&) = delete;    \
    void operator=(const TypeName&) = delete
#endif
#ifndef FALLTHROUGH_INTENDED
#define FALLTHROUGH_INTENDED [[fallthrough]]
#endif
#ifndef GUARDED_BY
#define GUARDED_BY(x)
#endif
#ifndef REQUIRES
#define REQUIRES(x)
#endif
#ifndef EXCLUDES
#define EXCLUDES(x)
#endif
