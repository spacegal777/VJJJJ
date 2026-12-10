#pragma once
// GPU device, one backend per platform (ADR-049): device_d3d12.hpp (Windows) and
// device_metal.hpp (macOS). Both provide Device::create(DeviceDesc), adapter_name(),
// validation_active(), fence values (signal / wait_cpu / completed_value / next_signal_value /
// wait_idle), validation counters and deferred release.

#if defined(_WIN32)
#include "vjjjj/rhi/device_d3d12.hpp"
#elif defined(__APPLE__)
#include "vjjjj/rhi/device_metal.hpp"
#else
#error "no GPU backend for this platform"
#endif
