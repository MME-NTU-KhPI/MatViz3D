#include "opencl_runtime.h"

#include <cstdlib>
#include <mutex>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace clrt {

namespace {

void* openLibrary(const std::string& name)
{
#ifdef _WIN32
    return reinterpret_cast<void*>(LoadLibraryA(name.c_str()));
#else
    return dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

void* symbol(void* library, const char* name)
{
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name));
#else
    return dlsym(library, name);
#endif
}

std::vector<std::string> candidates()
{
    if (const char* named = std::getenv("MATVIZ_OPENCL_LIBRARY"); named && *named) return { named };
#if defined(_WIN32)
    return { "OpenCL.dll" };
#elif defined(__APPLE__)
    return { "/System/Library/Frameworks/OpenCL.framework/OpenCL" };
#else
    return { "libOpenCL.so.1", "libOpenCL.so" };
#endif
}

template <typename F>
bool bind(void* library, const char* name, F& slot, std::string& missing)
{
    slot = reinterpret_cast<F>(symbol(library, name));
    if (!slot) missing += missing.empty() ? name : std::string(", ") + name;
    return slot != nullptr;
}

} // namespace

const Api* load(std::string* why)
{
    static std::once_flag once;
    static Api api;
    static bool ok = false;
    static std::string reason;
    std::call_once(once, [] {
        void* library = nullptr;
        std::string tried;
        for (const std::string& name : candidates()) {
            library = openLibrary(name);
            if (library) break;
            tried += tried.empty() ? name : ", " + name;
        }
        if (!library) {
            reason = "no OpenCL library (" + tried + "): no GPU driver with OpenCL";
            return;
        }
        // The library stays open for the life of the program.
        std::string missing;
        bind(library, "clGetPlatformIDs", api.GetPlatformIDs, missing);
        bind(library, "clGetPlatformInfo", api.GetPlatformInfo, missing);
        bind(library, "clGetDeviceIDs", api.GetDeviceIDs, missing);
        bind(library, "clGetDeviceInfo", api.GetDeviceInfo, missing);
        bind(library, "clCreateContext", api.CreateContext, missing);
        bind(library, "clCreateCommandQueue", api.CreateCommandQueue, missing);
        bind(library, "clCreateBuffer", api.CreateBuffer, missing);
        bind(library, "clReleaseMemObject", api.ReleaseMemObject, missing);
        bind(library, "clCreateProgramWithSource", api.CreateProgramWithSource, missing);
        bind(library, "clBuildProgram", api.BuildProgram, missing);
        bind(library, "clGetProgramBuildInfo", api.GetProgramBuildInfo, missing);
        bind(library, "clReleaseProgram", api.ReleaseProgram, missing);
        bind(library, "clCreateKernel", api.CreateKernel, missing);
        bind(library, "clReleaseKernel", api.ReleaseKernel, missing);
        bind(library, "clSetKernelArg", api.SetKernelArg, missing);
        bind(library, "clGetKernelWorkGroupInfo", api.GetKernelWorkGroupInfo, missing);
        bind(library, "clEnqueueNDRangeKernel", api.EnqueueNDRangeKernel, missing);
        bind(library, "clEnqueueReadBuffer", api.EnqueueReadBuffer, missing);
        bind(library, "clEnqueueWriteBuffer", api.EnqueueWriteBuffer, missing);
        bind(library, "clEnqueueCopyBuffer", api.EnqueueCopyBuffer, missing);
        bind(library, "clFinish", api.Finish, missing);
        if (!missing.empty()) {
            reason = "the OpenCL library lacks " + missing;
            return;
        }
        ok = true;
    });
    if (!ok && why) *why = reason;
    return ok ? &api : nullptr;
}

std::string errorName(cl_int code)
{
    const char* name = nullptr;
    switch (code) {
    case 0: name = "CL_SUCCESS"; break;
    case -1: name = "CL_DEVICE_NOT_FOUND"; break;
    case -2: name = "CL_DEVICE_NOT_AVAILABLE"; break;
    case -3: name = "CL_COMPILER_NOT_AVAILABLE"; break;
    case -4: name = "CL_MEM_OBJECT_ALLOCATION_FAILURE"; break;
    case -5: name = "CL_OUT_OF_RESOURCES"; break;
    case -6: name = "CL_OUT_OF_HOST_MEMORY"; break;
    case -11: name = "CL_BUILD_PROGRAM_FAILURE"; break;
    case -30: name = "CL_INVALID_VALUE"; break;
    case -33: name = "CL_INVALID_DEVICE"; break;
    case -34: name = "CL_INVALID_CONTEXT"; break;
    case -36: name = "CL_INVALID_COMMAND_QUEUE"; break;
    case -38: name = "CL_INVALID_MEM_OBJECT"; break;
    case -44: name = "CL_INVALID_PROGRAM"; break;
    case -45: name = "CL_INVALID_PROGRAM_EXECUTABLE"; break;
    case -46: name = "CL_INVALID_KERNEL_NAME"; break;
    case -48: name = "CL_INVALID_KERNEL"; break;
    case -49: name = "CL_INVALID_ARG_INDEX"; break;
    case -50: name = "CL_INVALID_ARG_VALUE"; break;
    case -51: name = "CL_INVALID_ARG_SIZE"; break;
    case -52: name = "CL_INVALID_KERNEL_ARGS"; break;
    case -54: name = "CL_INVALID_WORK_GROUP_SIZE"; break;
    case -55: name = "CL_INVALID_WORK_ITEM_SIZE"; break;
    case -61: name = "CL_INVALID_BUFFER_SIZE"; break;
    case -1001: name = "CL_PLATFORM_NOT_FOUND_KHR"; break;
    default: break;
    }
    return std::string(name ? name : "OpenCL error") + " (" + std::to_string(code) + ")";
}

} // namespace clrt
