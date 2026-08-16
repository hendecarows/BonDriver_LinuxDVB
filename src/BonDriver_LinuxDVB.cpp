// SPDX-License-Identifier: MIT
/*
 * BonDriver for Linux DVB (BonDriver_LinuxDVB.cpp)
 *
 * Copyright (c) 2021 nns779
 *               2026 hendecarows
 */

#include "BonDriver_LinuxDVB.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <thread>

#include <iconv.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <dlfcn.h>

#include <plog/Log.h>
#include <plog/Initializers/ConsoleInitializer.h>
#include <plog/Formatters/FuncMessageFormatter.h>

#include "runtime_error.hpp"

namespace BonDriver_LinuxDVB {

BonDriver::BonDriver(config::Config& config) :
	iorp_(*this)
{
	try {
		strutil::CharConv cv{"UTF-8", "UTF-16LE"};

		auto sct = config.Get("BonDriver_LinuxDVB");

		auto loglevel = sct.GetInt("LogLevel", 3);
		if (!plog::get()) {
			plog::init<plog::FuncMessageFormatter>(static_cast<plog::Severity>(loglevel), plog::streamStdErr);
		} else {
			plog::get()->setMaxSeverity(static_cast<plog::Severity>(loglevel));

		}

		auto name = sct.GetStr("Name", "LinuxDVB");
		name_ = cv.Convert<std::u16string>(name);

		if (!sct.GetIntValues("DvbAdapter", dvb_adapters_)) {
			auto value = sct.GetStr("DvbAdapter", "not defined");
			throw RuntimeError(std::format("DvbAdapter error: {}", value));
		}

		auto dvb_loglevel = sct.GetUInt("DvbLogLevel", 0);
		auto country_code = sct.GetStr("DvbCountryCode", "JP");
		auto buffer_size = sct.GetUInt("DvbBufferSize", 4096 * 8 * 188);
		auto frontend_nr = sct.GetInt("DvbFrontend", 0);
		auto demux_nr = sct.GetInt("DvbDemux", 0);
		auto dvr_nr = sct.GetInt("DvbDvr", 0);

		PLOGD << "plog init = " << plog::get()->getInstance();
		PLOGD << "LogLevel = " << plog::get()->getMaxSeverity();
		PLOGD << "Name = " << name;
		PLOGD << "DvbLogLevel = " << dvb_loglevel;
		PLOGD << "DvbAdapter = " << dvb_adapters_;
		PLOGD << "DvbFrontend = " << frontend_nr;
		PLOGD << "DvbDemux = " << demux_nr;
		PLOGD << "DvbDvr = " << dvr_nr;
		PLOGD << "DvbCountryCode = " << country_code;
		PLOGD << "DvbBufferSize = " << buffer_size;

		device_.SetLogLevel(loglevel);
		device_.SetDvbLogLevel(dvb_loglevel);
		device_.SetCountryCode(country_code);
		device_.SetBufferSize(buffer_size);

		dvb_frontend_nr_ = frontend_nr;
		dvb_demux_nr_ = demux_nr;
		dvb_dvr_nr_ = dvr_nr;

		// TSバッファ設定
		auto num_packets = sct.GetInt("NumberOfPacketsPerBuffer", 2048);
		auto max_buffers = sct.GetInt("MaximumNumberOfBuffers", 32);
		auto min_buffers = sct.GetInt("MinimumNumberOfBuffers", 2);
		auto max_channels = sct.GetIntMinMax("MaximumNumberOfChannels", 300, 300, 1000);

		PLOGD << "NumberOfPacketsPerBuffer = " << num_packets;
		PLOGD << "MaximumNumberOfBuffers = " << max_buffers;
		PLOGD << "MinimumNumberOfBuffers = " << min_buffers;
		PLOGD << "MaximumNumberOfChannels = " << max_channels;

		if (num_packets <= 0) {
			throw RuntimeError("NumberOfPacketsPerBuffer <= 0");
		}
		if (max_buffers <= 0) {
			throw RuntimeError("MaximumNumberOfBuffers <= 0");
		}
		if (min_buffers <= 0) {
			throw RuntimeError("MinimumNumberOfBuffers <= 0");
		}
		if (max_buffers < min_buffers) {
			throw RuntimeError("MaximumNumberOfBuffers < MinimumNumberOfBuffers");
		}

		// チャンネル空間に対する設定
		auto spaces = strutil::Split(config.Get("Space").Get("Space"));
		for (auto v : spaces) {
			v = "Space." + v;
			PLOGD << v;
			auto subspace_sct = config.Get(v);
			auto subspace_ch_sct = config.Get(v + ".Channel");

			auto& space = space_.emplace_back(cv, subspace_sct);
			space.AddChannel(cv, subspace_ch_sct, max_channels);

			if (device_.GetDeliverySystem(space.GetSystem()) == SYS_UNDEFINED) {
				throw RuntimeError(std::format("unknown system: {}", space.GetSystem()));
			}
		}


		ioq_.reset(new IoQueue(IoQueue::IoOperation::READ, iorp_, 188 * num_packets, max_buffers, min_buffers));
	} catch (const std::exception& e) {
		PLOGE << e.what();
		throw;
	}
}

BonDriver::~BonDriver()
{
	PLOGV << __func__;

	CloseTuner();
}

const bool BonDriver::OpenTuner(void)
{
	PLOGV << __func__;

	std::lock_guard<std::mutex> lock(mtx_);

	if (device_.HasDevice()) {
		return true;
	}

	for (const auto& adapter_nr : dvb_adapters_) {
		auto code = device_.OpenFrontend(adapter_nr, dvb_frontend_nr_);
		if (code == 0) {
			PLOGI << "successfully opened dvb adapter = " << adapter_nr;
			dvb_adapter_nr_ = adapter_nr;
			return true;
		}

		PLOGI << "dvb adapter =  " << adapter_nr << " is unavailable (code = " << code << "). Trying next...";
	}

	PLOGE << "failed to open any of the specified dvb adapters = " << dvb_adapters_;
	return false;
}

void BonDriver::CloseTuner(void)
{
	PLOGV << __func__;

	std::lock_guard<std::mutex> lock(mtx_);

	ioq_->Stop();
	device_.CloseDevice();
	current_space_.store(0, std::memory_order_release);
	current_channel_.store(0, std::memory_order_release);
	current_lnb_power_mode_.store(0, std::memory_order_release);
}

const bool BonDriver::SetChannel(const uint8_t bCh)
{
	return SetChannel(0, bCh);
}

const float BonDriver::GetSignalLevel(void)
{
	return device_.GetCNR();
}

const uint32_t BonDriver::WaitTsStream(const uint32_t dwTimeOut)
{
	return (ioq_->WaitDataBuffer(std::chrono::milliseconds((dwTimeOut == INFINITE) ? 0 : dwTimeOut))) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

const uint32_t BonDriver::GetReadyCount(void)
{
	return ioq_->GetDataBufferCount() + (ioq_->HaveReadingBuffer() ? 1 : 0);
}

const bool BonDriver::GetTsStream(uint8_t *pDst, uint32_t *pdwSize, uint32_t *pdwRemain)
{
	if (!pDst || !pdwSize) {
		return false;
	}

	std::size_t size, remain;

	if (!ioq_->Read(pDst, size, remain, false)) {
		return false;
	}

	*pdwSize = static_cast<uint32_t>(size);
	if (pdwRemain) {
		*pdwRemain = static_cast<uint32_t>(remain);
	}

	return true;
}

const bool BonDriver::GetTsStream(uint8_t **ppDst, uint32_t *pdwSize, uint32_t *pdwRemain)
{
	if (!ppDst || !pdwSize) {
		return false;
	}

	std::size_t size, remain;

	if (!ioq_->ReadBuffer(reinterpret_cast<void **>(ppDst), size, remain, false)) {
		return false;
	}

	*pdwSize = static_cast<uint32_t>(size);
	if (pdwRemain) {
		*pdwRemain = static_cast<uint32_t>(remain);
	}

	return true;
}

void BonDriver::PurgeTsStream(void)
{
	ioq_->PurgeDataBuffer();
}

void BonDriver::Release(void)
{
	PLOGV << __func__;

	DestroyInstance();
}

const char16_t *BonDriver::GetTunerName(void)
{
	PLOGV << __func__;

	return name_.c_str();
}

const bool BonDriver::IsTunerOpening(void)
{
	PLOGV << __func__;

	std::lock_guard<std::mutex> lock(mtx_);

	return (device_.HasDevice()) ? true : false;
}

const char16_t *BonDriver::EnumTuningSpace(const uint32_t dwSpace)
{
	PLOGV << __func__;

	try {
		return space_.at(dwSpace).GetName().c_str();
	} catch (const std::out_of_range&) {
		return NULL;
	}
}

const char16_t *BonDriver::EnumChannelName(const uint32_t dwSpace, const uint32_t dwChannel)
{
	PLOGV << __func__;

	try {
		return space_.at(dwSpace).GetChannel(dwChannel).GetName().c_str();
	} catch (const std::out_of_range&) {
		return NULL;
	}
}

const bool BonDriver::SetChannel(const uint32_t dwSpace, const uint32_t dwChannel)
{
	PLOGV << __func__;

	std::lock_guard<std::mutex> lock(mtx_);

	if (!device_.HasDevice()) {
		PLOGE << "no such dvb device";
		return false;
	}

	PLOGD << "dwSpace = " << dwSpace;
	PLOGD << "dwChannel = " << dwChannel;

	try {
		auto code = 0;
		const auto& space = space_.at(dwSpace);
		const auto& channel = space.GetChannel(dwChannel);
		auto system = device_.GetDeliverySystem(space.GetSystem());
		auto freq = device_.GetFrequency(system, channel.GetFrequencyNumber(), space.GetFrequencyMode());

		auto adapter_nr = device_.GetAdapterNumber();
		auto frontend_nr = space.GetDvbFrontend() < 0 ? dvb_frontend_nr_ : space.GetDvbFrontend();
		auto demux_nr = space.GetDvbDemux() < 0 ? dvb_demux_nr_ : space.GetDvbDemux();
		auto dvr_nr = space.GetDvbDvr() < 0 ? dvb_dvr_nr_ : space.GetDvbDvr();

		space.Dump();
		channel.Dump();
		PLOGD << "frequency = " << freq;

		// TS取得スレッドを停止
		ioq_->Stop();

		// DVB Frontendが変更される場合
		if (frontend_nr != device_.GetFrontendNumber()) {
			PLOGD << "frontend changed from " << device_.GetFrontendNumber() << " to " << frontend_nr;
			device_.CloseDevice();
		}

		code = device_.OpenFrontend(adapter_nr, frontend_nr);
		if (code < 0) {
			throw RuntimeError(std::format("DvbDevice::OpenFrontend({}) failed", frontend_nr, code));
		}

		// LNB電源状態を変更
		code = device_.SetLnbPower(space.GetLnbPowerMode());
		if (code) {
			throw RuntimeError(std::format("DvbDevice::SetLnbPower({}) failed", space.GetLnbPowerMode()), code);
		}

		// 放送方式を変更
		code = device_.SetDeliverySystem(system);
		if (code) {
			throw RuntimeError(std::format("DvbDevice::SetDeliverySystem({}) failed", space.GetSystem()), code);
		}

		// チャンネル変更
		auto freq_interval = std::chrono::milliseconds(space.GetSetFrequencyInterval());
		auto lock_interval = std::chrono::milliseconds(space.GetCheckLockInterval());
		auto has_lock = false;
		auto has_ts = false;
		uint32_t fe_status = 0;
		auto dvr_status = 0;
		for (auto set_channel = 0; set_channel < space.GetSetChannelAttempts(); set_channel++) {
			PLOGD << "set_channel = " << set_channel;

			// チャンネル周波数変更
			for (auto set_frequency = 0; set_frequency < space.GetSetFrequencyAttempts(); set_frequency++) {
				PLOGD << "set_frequency = " << set_frequency;
				code = device_.SetFrequency(system, freq, channel.GetTsidTsmfNumber());
				if (code) {
					throw RuntimeError("DvbDevice::SetFreqency() failed", code);
				}

				std::this_thread::sleep_for(freq_interval);
			}

			// チャンネルロック確認
			for (auto check_channel = 0; check_channel < space.GetCheckLockAttempts(); check_channel++) {
				PLOGD << "check_channel = " << check_channel;
				code = device_.GetFrontendStatus(&fe_status, &has_lock);
				if (code) {
					throw RuntimeError("DvbDevice::GetFrontendStatus() failed", code);
				}
				PLOGD << "frontend status = " << std::hex << fe_status << std::dec
					<< " lock = " << std::boolalpha << has_lock;

				if (has_lock) {
					break;
				}
				std::this_thread::sleep_for(lock_interval);
			}

			if (!has_lock) {
				continue;
			}

			// Demuxデバイス初期化とDvrデバイスへのTS出力確認
			for (auto set_demux = 0; set_demux < space.GetSetDemuxAttempts(); set_demux++) {
				PLOGD << "set_demux = " << set_demux;

				// Demuxデバイスの初期化
				has_ts = false;
				device_.CloseDemux();
				code = device_.OpenDemux(demux_nr, dvr_nr);
				if (code < 0) {
					throw RuntimeError("DvbDevice::OpenDemux() failed", code);
				}

				// Dvrデバイスへの出力確認
				code = device_.GetDvrStatus(space.GetTimeoutInitialRead(), &dvr_status);
				PLOGD << "GetDvrStatus code = " << code << " status = " << dvr_status;
				if (code) {
					if (code == -ETIMEDOUT) {
						// 所定時間(TimeoutInitialRead)内にTSが出力されない場合
						has_ts = false;
						PLOGD << "GetDvrStatus: timeout";
					} else {
						throw RuntimeError("DvbDevice::GetDvrStatus failed", code);
					}
				} else {
					PLOGD << "GetDvrStatus: ready";
					has_ts = true;
					break;
				}
			}

			if (has_ts) {
				break;
			}
		}

		if (!has_lock || !has_ts) {
			throw RuntimeError(std::format("failed to set channel at dwSpace = {} dwChannel = {}", dwSpace, dwChannel));
		}

		device_.SetTsmfConfig(space.GetTsmfMode(), channel.GetTsidTsmfNumber(), space.GetTsmfNullMode());
		device_.SetTimeoutRead(space.GetTimeoutRead());
		device_.SetReadInterval(space.GetReadInterval());
		current_space_.store(dwSpace, std::memory_order_release);
		current_channel_.store(dwChannel, std::memory_order_release);
		current_lnb_power_mode_.store(space.GetLnbPowerMode(), std::memory_order_release);
		ioq_->Start();

	} catch (const std::exception& e) {
		PLOGE << e.what();
		return false;
	}

	return true;
}

const uint32_t BonDriver::GetCurSpace(void)
{
	return current_space_.load(std::memory_order_acquire);
}

const uint32_t BonDriver::GetCurChannel(void)
{
	return current_channel_.load(std::memory_order_acquire);
}

BonDriver::Space::Channel::Channel(const std::string& name_u8, const std::u16string& name, int32_t number, int32_t slot) :
	name_u8_(name_u8), name_(name), number_(number), tsid_(slot)
{
}

void BonDriver::Space::Channel::Dump() const
{
	PLOGD << "ChannelName = " << GetNameUtf8();
	PLOGD << "FrequencyNumber = " << GetFrequencyNumber();
	PLOGD << "TsidTsmfNumber = " << GetTsidTsmfNumber();
}

BonDriver::Space::Space(strutil::CharConv& cv, config::Config::Section& sct)
{
	name_u8_ = sct.Get("Name");
	name_ = cv.Convert<std::u16string>(name_u8_);
	system_ = sct.Get("System");
	dvb_frontend_ = sct.GetIntMinMax("DvbFrontend", -1, -1, 50);
	dvb_demux_ = sct.GetIntMinMax("DvbDemux", -1, -1, 50);
	dvb_dvr_ = sct.GetIntMinMax("DvbDvr", -1, -1, 50);
	frequency_mode_ = sct.GetIntMinMax("FrequencyMode", 0, 0, 2);
	lnb_power_mode_ = sct.GetIntMinMax("LnbPowerMode", 0, 0, 2);
	set_frequency_attempts_ = sct.GetIntMinMax("SetFrequencyAttempts", 1, 1, 5);
	set_frequency_interval_ = sct.GetIntMinMax("SetFrequencyInterval", 0, 0, 5000);
	set_channel_attempts_ = sct.GetIntMinMax("SetChannelAttempts", 1, 1, 10);
	set_demux_attempts_ = sct.GetIntMinMax("SetChannelAttempts", 1, 1, 10);
	check_lock_attempts_ = sct.GetIntMinMax("CheckLockAttempts", 12, 1, 100);
	check_lock_interval_ = sct.GetIntMinMax("CheckLockInterval", 250, 0, 1000);
	timeout_initial_read_ =  sct.GetIntMinMax("TimeoutInitialRead", 3000, 1, 10000);
	timeout_read_ =  sct.GetIntMinMax("TimeoutRead", 500, 1, 2000);
	read_interval_ = sct.GetIntMinMax("ReadInterval", 20, 0, 1000);
	tsmf_mode_ = sct.GetIntMinMax("TsmfMode", 0, 0, 1);
	tsmf_null_mode_ = sct.GetIntMinMax("TsmfNullMode", 0, 0, 1);
}

void BonDriver::Space::AddChannel(strutil::CharConv& cv, config::Config::Section& sct, int32_t max_channels)
{
	for (auto i = 0; i < max_channels; i++) {
		auto ch = std::format("Ch{}", i);
		try {
			auto str = sct.GetStr(ch, "");
			if (str.empty()) {
				PLOGD << ch << " is undefined and exit";
				break;
			}

			auto data = strutil::Split(str);
			if (data.size() != 3) {
				PLOGD << ch << '=' << str << " data size mismatch and exit";
				break;
			}

			auto name = cv.Convert<std::u16string>(data[0]);
			auto number = std::stoi(data[1], nullptr, 0);
			auto slot = std::stoi(data[2], nullptr, 0);
			channel_.emplace_back(data[0], name, number, slot);
		} catch (const std::exception& e) {
			PLOGE << e.what();
			break;
		}
	}
}

void BonDriver::Space::Dump() const
{
	PLOGD << "Space = " << GetNameUtf8();
	PLOGD << "System = " << GetSystem();
	PLOGD << "DvbFrontend = " << GetDvbFrontend();
	PLOGD << "DvbDemux = " << GetDvbDemux();
	PLOGD << "DvbDvr = " << GetDvbDvr();
	PLOGD << "FrequencyMode = " << GetFrequencyMode();
	PLOGD << "LnbPowerMode = " << GetLnbPowerMode();
	PLOGD << "SetChannelAttempts = " << GetSetChannelAttempts();
	PLOGD << "SetFrequencyAttempts = " << GetSetFrequencyAttempts();
	PLOGD << "SetFrequencyInterval = " << GetSetFrequencyInterval();
	PLOGD << "CheckLockAttempts = " << GetCheckLockAttempts();
	PLOGD << "CheckLockInterval = " << GetCheckLockInterval();
	PLOGD << "TimeoutInitialRead = " << GetTimeoutInitialRead();
	PLOGD << "TimeoutRead = " << GetTimeoutRead();
	PLOGD << "ReadInterval = " << GetReadInterval();
	PLOGD << "TsmfMode = " << GetTsmfMode();
	PLOGD << "TsmfNullMode = " << GetTsmfNullMode();
}

bool BonDriver::ReadProvider::Start()
{
	PLOGV << "Start";
	return true;
}

void BonDriver::ReadProvider::Stop()
{
	PLOGV << "Stop";
}

bool BonDriver::ReadProvider::Do(void *buf, std::size_t& size)
{
	auto count = parent_.device_.ReadStream(buf, size);
	if (count < 0) {
		switch (count) {
		case -EAGAIN:
			PLOGD << "return EAGAIN = " << count;
			break;
		case -EOVERFLOW:
			PLOGW << "return EOVERFLOW = " << count;
			break;
		case -ETIMEDOUT:
			PLOGW << "return ETIMEDOUT = " << count;
			return false;
			break;
		case -EBADFD:
			PLOGE << "return EBADFD = " << count;
			return false;
		case -ENODEV:
			PLOGD << "return ENODEV = " << count;
			return false;
		default:
			PLOGE << "return errno = " << count;
			return false;
		}
		count = 0;
	}

#ifdef READ_COUNT
	PLOGV << "count = " << count;
#endif
	size = count;
	return true;
}

std::mutex BonDriver::instance_mtx_;
BonDriver *BonDriver::instance_ = nullptr;

BonDriver * BonDriver::GetInstance()
{
	std::lock_guard<std::mutex> lock(instance_mtx_);

	if (!instance_) {
		try {
			Dl_info dli;
			if (!::dladdr(reinterpret_cast<void *>(GetInstance), &dli)) {
				return nullptr;
			}

			std::filesystem::path p = dli.dli_fname;
			if (p.stem().empty() || p.extension() != ".so") {
				return nullptr;
			}

			// 以下の順で読み込む
			// (1)BonDriver_LinuxDVB.ini
			// (2)BonDriver_LinuxDVB.so.ini
			config::Config config;
			if (!config.Load(p.replace_extension(".ini"))) {
				if (!config.Load(p.replace_extension(".so.ini"))) {
					return nullptr;
				}
			}

			instance_ = new BonDriver(config);
		} catch (...) {
			return nullptr;
		}
	}

	return instance_;
}

void BonDriver::DestroyInstance()
{
	std::lock_guard<std::mutex> lock(instance_mtx_);

	if (instance_) {
		delete instance_;
		instance_ = nullptr;
	}

	return;
}

extern "C" IBonDriver * CreateBonDriver()
{
	return BonDriver::GetInstance();
}

} // namespace BonDriver_LinuxDVB
