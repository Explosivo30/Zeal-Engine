#pragma once

#ifdef ENGINE_RUNTIME_EXPORTS

#define ENGINE_API __declspec(dllexport)

#else

#define ENGINE_API __declspec(dllimport)

#endif