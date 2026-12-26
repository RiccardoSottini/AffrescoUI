/// @file
/// The microphone, through miniaudio (Capture.hpp).

#include "affresco/audio/Capture.hpp"

#include <miniaudio.h>

#include <memory>
#include <string>
#include <utility>

namespace affresco::audio {

/// The context and the device, whose address miniaudio's thread keeps.
struct Capture::Device {
	Samples samples;            ///< Gets every block.
	ma_context context{};       ///< The backend.
	/// The microphone, which ma_device_init() fills in.
	ma_device device{};         // NOLINT(bugprone-invalid-enum-default-initialization): miniaudio's own structure
	bool contextOpened = false; ///< The context is to be closed.
	bool deviceOpened = false;  ///< The device is to be closed.

	Device() = default;
	Device(const Device&) = delete;
	Device(Device&&) = delete;
	Device& operator=(const Device&) = delete;
	Device& operator=(Device&&) = delete;
	/// Stops the device, waiting for its thread, and closes the backend.
	~Device() {
		if(deviceOpened) ma_device_uninit(&device);
		if(contextOpened) ma_context_uninit(&context);
	}

	/// miniaudio's data callback: hands a block on.
	/// @param device The device; its user data is the Device.
	/// @param output Unused (capture only).
	/// @param input The samples.
	/// @param frames How many.
	static void heard(ma_device* device, void* output, const void* input, ma_uint32 frames) {
		static_cast<void>(output);
		if(input) static_cast<Device*>(device->pUserData)->samples({static_cast<const std::int16_t*>(input), frames});
	}
};

Capture::Capture(std::unique_ptr<Device> device) : device_(std::move(device)) {}

Capture::~Capture() = default;

std::unique_ptr<Capture> Capture::open(Samples samples, std::string& error, bool null) {
	auto device = std::make_unique<Device>();
	device->samples = std::move(samples);
	const auto failed = [&error](ma_result result) {
		error = ma_result_description(result);
		return nullptr;
	};
	const ma_backend nullBackend = ma_backend_null;
	ma_result result = ma_context_init(null ? &nullBackend : nullptr, null ? 1 : 0, nullptr, &device->context);
	if(result != MA_SUCCESS) return failed(result);
	device->contextOpened = true;
	ma_device_config config = ma_device_config_init(ma_device_type_capture);
	config.capture.format = ma_format_s16;
	config.capture.channels = 1;
	config.sampleRate = sampleRate;
	config.periodSizeInMilliseconds = 50;
	config.dataCallback = Device::heard;
	config.pUserData = device.get();
	result = ma_device_init(&device->context, &config, &device->device);
	if(result != MA_SUCCESS) return failed(result);
	device->deviceOpened = true;
	result = ma_device_start(&device->device);
	if(result != MA_SUCCESS) return failed(result);
	return std::unique_ptr<Capture>(new Capture(std::move(device)));
}

} // namespace affresco::audio
