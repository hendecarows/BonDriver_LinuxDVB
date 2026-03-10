// SPDX-License-Identifier: MIT
/*
 * dvb device operation class (dvb_device.hpp)
 *
 * Copyright (c) 2026 hendecarows
 */

#pragma once

#include <cstdint>

#include <atomic>
#include <chrono>
#include <format>
#include <string>
#include <vector>
#include <thread>

#include <plog/Log.h>
#include <plog/Initializers/ConsoleInitializer.h>
#include <plog/Formatters/FuncMessageFormatter.h>

extern "C"
{
#include <libdvbv5/dvb-dev.h>
}

#include "TSMF.h"

namespace BonDriver_LinuxDVB {

class DvbDevice final {
public:
	DvbDevice() {
		if (!plog::get()) {
			plog::init<plog::FuncMessageFormatter>(plog::Severity::info, plog::streamStdErr);
		}
		PLOGV << __func__;
	}
	~DvbDevice() {
		PLOGV << __func__;
		CloseDevice();
	}

	bool HasDevice() const noexcept { return device_ ? true : false; }
	uint32_t GetLogLevel() const noexcept { return log_level_; }
	uint32_t GetDvbLogLevel() const noexcept { return dvb_log_level_; }
	const std::string& GetCountryCode() const noexcept { return country_code_; }
	const std::string& GetLnbName() const noexcept { return lnb_name_; }
	uint32_t GetBufferSize() const noexcept { return buffer_size_; }
	int32_t GetTimeoutRead() const noexcept { return timeout_read_; }
	int32_t GetReadInterval() const noexcept { return read_interval_; }
	int32_t GetTsmfMode() const noexcept { return tsmf_mode_; }
	int32_t GetTsmfTsNumber() const noexcept { return tsmf_ts_number_; }
	int32_t GetTsmfNullMode() const noexcept { return tsmf_null_mode_; }

	int32_t GetAdapterNumber() const noexcept { return adapter_nr_; }
	int32_t GetFrontendNumber() const noexcept { return frontend_nr_; }
	int32_t GetDemuxNumber() const noexcept { return demux_nr_; }
	int32_t GetDvrNumber() const noexcept { return dvr_nr_; }

	void SetCountryCode(const std::string& country) noexcept { country_code_ = country; }
	void SetLnbName(const std::string& name) noexcept { lnb_name_ = name; }
	void SetLogLevel(uint32_t level) {
		log_level_ = level;
		plog::get()->setMaxSeverity(static_cast<plog::Severity>(level));
	}
	void SetDvbLogLevel(uint32_t level) noexcept { dvb_log_level_ = level; }
	void SetBufferSize(uint32_t size) noexcept { buffer_size_ = size; }
	void SetTimeoutRead(int32_t msec) noexcept { timeout_read_ = msec; }
	void SetReadInterval(int32_t msec) noexcept { read_interval_ = msec; }

	void SetAdapterNumber(int32_t number) noexcept { adapter_nr_= number; }
	void SetFrontendNumber(int32_t number) noexcept { frontend_nr_= number; }
	void SetDemuxNumber(int32_t number) noexcept { demux_nr_= number; }
	void SetDvrNumber(int32_t number) noexcept { dvr_nr_= number; }

	int32_t OpenFrontend();
	int32_t OpenDemux();
	void CloseDemux();
	void CloseFrontend();
	void CloseDevice();
	int32_t SetLnbPower(int32_t lnb_power_mode);
	float GetCNR() const;
	int32_t SetDeliverySystem(fe_delivery_system system) const;
	bool SetFrequency(fe_delivery_system system, uint32_t frequency, uint32_t stream_id) const;
	int32_t GetFrontendStatus(uint32_t *pstatus, bool *plock) const;
	int32_t GetDvrStatus(int32_t timeout, int32_t *pstatus) const;
	ssize_t ReadStream(void *buf, size_t size);
	fe_delivery_system GetDeliverySystem(const std::string& sys_str) const;
	uint32_t GetFrequency(fe_delivery_system system, int32_t freq_number, int32_t round_mode) const;
	void SetTsmfConfig(int32_t mode, int32_t ts_number = 0, int32_t null_mode = 0);

private:
	dvb_device* device_ = nullptr;
	uint32_t log_level_ = 3;
	uint32_t dvb_log_level_ = 0;
	std::string country_code_ = "JP";
	std::string lnb_name_ = "110BS";
	uint32_t buffer_size_ = 4096 * 8 * 188;
	int32_t frequency_limit_khz_ = 90000;
	int32_t timeout_read_ = 500;
	int32_t read_interval_ = 20;
	int32_t tsmf_mode_ = 0;
	int32_t tsmf_ts_number_ = 0;
	int32_t tsmf_null_mode_ = 0;

	int32_t adapter_nr_ = 0;
	int32_t frontend_nr_ = 0;
	int32_t demux_nr_ = 0;
	int32_t dvr_nr_ = 0;
	int32_t lnb_power_mode_ = 0;
	dvb_open_descriptor* frontend_ = nullptr;
	dvb_open_descriptor* demux_ = nullptr;
	dvb_open_descriptor* dvr_ = nullptr;
	std::atomic_bool has_dvr_ = false;

	CTSMFParser tsmf_parser_;
	std::vector<uint8_t> temp_buf_;
	std::vector<uint8_t> new_buf_;

	int32_t GetFrequencyLimitkHz() const noexcept { return frequency_limit_khz_; }
	dvb_device* GetDevice() const noexcept { return device_; }
	dvb_v5_fe_parms* GetFeParms() const noexcept { return (device_ && device_->fe_parms) ? device_->fe_parms : nullptr; }
	dvb_open_descriptor* GetFrontend() const noexcept { return frontend_; }
	dvb_open_descriptor* GetDemux() const noexcept { return demux_; }
	dvb_open_descriptor* GetDvr() const noexcept { return dvr_; }

	int32_t SetCloseOnExec(int32_t fd) const;
	uint32_t GetFrequencySkHz(int32_t ch) const;
	uint32_t GetFrequencySIFkHz(int32_t ch) const;
	uint32_t GetFrequencyTHz(int32_t ch) const;
	uint32_t GetBandwidthHz(fe_delivery_system system) const;
	uint32_t GetSymbolRateSps(fe_delivery_system system) const;

	static void dvb_logger(int level, const char *fmt, ...);
	static void dvb_nologger(int level, const char *fmt, ...) {};
};

} // namespace BonDriver_LinuxDVB
