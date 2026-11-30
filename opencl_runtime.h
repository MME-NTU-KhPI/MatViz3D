#ifndef OPENCL_RUNTIME_H
#define OPENCL_RUNTIME_H

#include <cstddef>
#include <cstdint>
#include <string>

/**
 * OpenCL, loaded when the program runs.
 *
 * The GPU solver (fft_gpu_solver.h) talks to the graphics card through OpenCL,
 * which every desktop GPU driver brings: NVIDIA, AMD and Intel on Windows and
 * Linux (OpenCL.dll / libOpenCL.so.1, installed with the driver), Apple's GPUs
 * on macOS (OpenCL.framework). The library is opened with dlopen /
 * LoadLibrary at the first use, so the program needs no OpenCL headers or
 * library to build and still starts on a machine without one: the GPU is then
 * simply not there, and the caller solves on the CPU.
 *
 * Only what the solver uses is declared here, with the types and constants of
 * the Khronos headers (OpenCL 1.2, the version Apple ships).
 * MATVIZ_OPENCL_LIBRARY names another library file.
 */

#if defined(_WIN32) && !defined(_WIN64)
#define MATVIZ_CL_CALL __stdcall
#else
#define MATVIZ_CL_CALL
#endif

namespace clrt {

using cl_int = int32_t;
using cl_uint = uint32_t;
using cl_ulong = uint64_t;
using cl_bool = cl_uint;
using cl_bitfield = cl_ulong;
using cl_device_type = cl_bitfield;
using cl_mem_flags = cl_bitfield;
using cl_command_queue_properties = cl_bitfield;
using cl_platform_info = cl_uint;
using cl_device_info = cl_uint;
using cl_program_build_info = cl_uint;
using cl_kernel_work_group_info = cl_uint;
using cl_context_properties = intptr_t;

using cl_platform_id = struct _cl_platform_id*;
using cl_device_id = struct _cl_device_id*;
using cl_context = struct _cl_context*;
using cl_command_queue = struct _cl_command_queue*;
using cl_mem = struct _cl_mem*;
using cl_program = struct _cl_program*;
using cl_kernel = struct _cl_kernel*;
using cl_event = struct _cl_event*;

constexpr cl_int CL_SUCCESS = 0;
constexpr cl_bool CL_FALSE = 0;
constexpr cl_bool CL_TRUE = 1;
constexpr cl_device_type CL_DEVICE_TYPE_GPU = 1 << 2;
constexpr cl_platform_info CL_PLATFORM_VERSION = 0x0901;
constexpr cl_platform_info CL_PLATFORM_NAME = 0x0902;
constexpr cl_device_info CL_DEVICE_MAX_COMPUTE_UNITS = 0x1002;
constexpr cl_device_info CL_DEVICE_MAX_WORK_GROUP_SIZE = 0x1004;
constexpr cl_device_info CL_DEVICE_MAX_MEM_ALLOC_SIZE = 0x1010;
constexpr cl_device_info CL_DEVICE_GLOBAL_MEM_SIZE = 0x101F;
constexpr cl_device_info CL_DEVICE_LOCAL_MEM_SIZE = 0x1023;
constexpr cl_device_info CL_DEVICE_AVAILABLE = 0x1027;
constexpr cl_device_info CL_DEVICE_NAME = 0x102B;
constexpr cl_device_info CL_DEVICE_VENDOR = 0x102C;
constexpr cl_device_info CL_DEVICE_VERSION = 0x102F;
constexpr cl_device_info CL_DEVICE_HOST_UNIFIED_MEMORY = 0x1035;
constexpr cl_mem_flags CL_MEM_READ_WRITE = 1 << 0;
constexpr cl_mem_flags CL_MEM_READ_ONLY = 1 << 2;
constexpr cl_mem_flags CL_MEM_COPY_HOST_PTR = 1 << 5;
constexpr cl_context_properties CL_CONTEXT_PLATFORM = 0x1084;
constexpr cl_program_build_info CL_PROGRAM_BUILD_LOG = 0x1183;
constexpr cl_kernel_work_group_info CL_KERNEL_WORK_GROUP_SIZE = 0x11B0;

/// The entry points the solver uses, filled by load().
struct Api {
    cl_int (MATVIZ_CL_CALL* GetPlatformIDs)(cl_uint, cl_platform_id*, cl_uint*) = nullptr;
    cl_int (MATVIZ_CL_CALL* GetPlatformInfo)(cl_platform_id, cl_platform_info, size_t, void*, size_t*) = nullptr;
    cl_int (MATVIZ_CL_CALL* GetDeviceIDs)(cl_platform_id, cl_device_type, cl_uint, cl_device_id*, cl_uint*) = nullptr;
    cl_int (MATVIZ_CL_CALL* GetDeviceInfo)(cl_device_id, cl_device_info, size_t, void*, size_t*) = nullptr;
    cl_context (MATVIZ_CL_CALL* CreateContext)(const cl_context_properties*, cl_uint, const cl_device_id*,
                                               void (MATVIZ_CL_CALL*)(const char*, const void*, size_t, void*), void*, cl_int*) = nullptr;
    cl_command_queue (MATVIZ_CL_CALL* CreateCommandQueue)(cl_context, cl_device_id, cl_command_queue_properties, cl_int*) = nullptr;
    cl_mem (MATVIZ_CL_CALL* CreateBuffer)(cl_context, cl_mem_flags, size_t, void*, cl_int*) = nullptr;
    cl_int (MATVIZ_CL_CALL* ReleaseMemObject)(cl_mem) = nullptr;
    cl_program (MATVIZ_CL_CALL* CreateProgramWithSource)(cl_context, cl_uint, const char**, const size_t*, cl_int*) = nullptr;
    cl_int (MATVIZ_CL_CALL* BuildProgram)(cl_program, cl_uint, const cl_device_id*, const char*,
                                          void (MATVIZ_CL_CALL*)(cl_program, void*), void*) = nullptr;
    cl_int (MATVIZ_CL_CALL* GetProgramBuildInfo)(cl_program, cl_device_id, cl_program_build_info, size_t, void*, size_t*) = nullptr;
    cl_int (MATVIZ_CL_CALL* ReleaseProgram)(cl_program) = nullptr;
    cl_kernel (MATVIZ_CL_CALL* CreateKernel)(cl_program, const char*, cl_int*) = nullptr;
    cl_int (MATVIZ_CL_CALL* ReleaseKernel)(cl_kernel) = nullptr;
    cl_int (MATVIZ_CL_CALL* SetKernelArg)(cl_kernel, cl_uint, size_t, const void*) = nullptr;
    cl_int (MATVIZ_CL_CALL* GetKernelWorkGroupInfo)(cl_kernel, cl_device_id, cl_kernel_work_group_info, size_t, void*, size_t*) = nullptr;
    cl_int (MATVIZ_CL_CALL* EnqueueNDRangeKernel)(cl_command_queue, cl_kernel, cl_uint, const size_t*, const size_t*, const size_t*,
                                                  cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_int (MATVIZ_CL_CALL* EnqueueReadBuffer)(cl_command_queue, cl_mem, cl_bool, size_t, size_t, void*, cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_int (MATVIZ_CL_CALL* EnqueueWriteBuffer)(cl_command_queue, cl_mem, cl_bool, size_t, size_t, const void*, cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_int (MATVIZ_CL_CALL* EnqueueCopyBuffer)(cl_command_queue, cl_mem, cl_mem, size_t, size_t, size_t, cl_uint, const cl_event*, cl_event*) = nullptr;
    cl_int (MATVIZ_CL_CALL* Finish)(cl_command_queue) = nullptr;
};

/// The library and its entry points, loaded at the first call (thread-safe), or nullptr with `why` set.
const Api* load(std::string* why = nullptr);

/// "CL_OUT_OF_RESOURCES (-5)" for an error code.
std::string errorName(cl_int code);

} // namespace clrt

#endif // OPENCL_RUNTIME_H
