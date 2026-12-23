#pragma once
#include_next <windows.h>
#undef DEFINE_ENUM_FLAG_OPERATORS
#define DEFINE_ENUM_FLAG_OPERATORS(T) \
extern "C++" { \
inline constexpr T operator|(T a, T b) { return T(int(a) | int(b)); } \
inline constexpr T operator&(T a, T b) { return T(int(a) & int(b)); } \
inline constexpr T operator^(T a, T b) { return T(int(a) ^ int(b)); } \
inline constexpr T operator~(T a) { return T(~int(a)); } \
inline T &operator|=(T &a, T b) { return a = a | b; } \
inline T &operator&=(T &a, T b) { return a = a & b; } \
}
