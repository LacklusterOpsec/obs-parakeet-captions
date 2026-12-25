/*
 * device_api.cpp - stable C entry points for selecting the compute device of
 * the vendored parakeet.cpp runtime.
 *
 * parakeet.cpp keeps one process-global backend (pk::global_backend()) whose
 * device is chosen when the first model loads, from PARAKEET_DEVICE. These
 * wrappers expose the ggml device registry and let the OBS plugin reset that
 * backend before a worker starts. Call parakeet_capi_set_device only when no
 * model/context from this runtime is alive; the plugin enforces that with its
 * worker count.
 */

#include "ggml_graph.hpp"
#include "backend.hpp"
#include "ggml-backend.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

std::string g_device_error;

const char *type_name(enum ggml_backend_dev_type type)
{
	switch (type) {
	case GGML_BACKEND_DEVICE_TYPE_CPU:
		return "cpu";
	case GGML_BACKEND_DEVICE_TYPE_GPU:
		return "gpu";
	case GGML_BACKEND_DEVICE_TYPE_IGPU:
		return "igpu";
	case GGML_BACKEND_DEVICE_TYPE_ACCEL:
		return "accel";
	case GGML_BACKEND_DEVICE_TYPE_META:
		return "meta";
	default:
		return "unknown";
	}
}

bool iequals(const char *a, const char *b)
{
	if (!a || !b)
		return false;
	while (*a && *b) {
		if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b))
			return false;
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

ggml_backend_dev_t device_at(int index)
{
	const size_t count = ggml_backend_dev_count();
	if (index < 0 || (size_t)index >= count)
		return nullptr;
	return ggml_backend_dev_get((size_t)index);
}

} // namespace

extern "C" __declspec(dllexport) int parakeet_capi_device_count(void)
{
	return (int)ggml_backend_dev_count();
}

extern "C" __declspec(dllexport) const char *parakeet_capi_device_name(int index)
{
	ggml_backend_dev_t dev = device_at(index);
	return dev ? ggml_backend_dev_name(dev) : nullptr;
}

extern "C" __declspec(dllexport) const char *parakeet_capi_device_description(int index)
{
	ggml_backend_dev_t dev = device_at(index);
	const char *desc = dev ? ggml_backend_dev_description(dev) : nullptr;
	return desc ? desc : "";
}

extern "C" __declspec(dllexport) const char *parakeet_capi_device_type(int index)
{
	ggml_backend_dev_t dev = device_at(index);
	return dev ? type_name(ggml_backend_dev_type(dev)) : nullptr;
}

extern "C" __declspec(dllexport) const char *parakeet_capi_device_error(void)
{
	return g_device_error.c_str();
}

extern "C" __declspec(dllexport) int parakeet_capi_set_device(const char *name)
{
	const std::string want = name ? name : "";
	const size_t count = ggml_backend_dev_count();
	bool valid = want.empty() || iequals(want.c_str(), "cpu");

	if (!valid) {
		for (size_t i = 0; i < count; ++i) {
			ggml_backend_dev_t dev = ggml_backend_dev_get(i);
			const char *dev_name = dev ? ggml_backend_dev_name(dev) : nullptr;
			if (dev_name && iequals(want.c_str(), dev_name)) {
				valid = true;
				break;
			}
		}
	}
	if (!valid) {
		g_device_error = "unknown compute device '" + want + "'";
		return 0;
	}

	/* Caller guarantees no model/context is alive. Drop the process-global
	 * backend so the next model load constructs it with the new device. */
	pk::shutdown_backend();

	if (_putenv_s("PARAKEET_DEVICE", want.c_str()) != 0) {
		g_device_error = "could not set PARAKEET_DEVICE";
		return 0;
	}
	g_device_error.clear();
	return 1;
}

extern "C" __declspec(dllexport) const char *parakeet_capi_active_device(void)
{
	return pk::global_backend().device_name();
}
