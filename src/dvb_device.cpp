// SPDX-License-Identifier: MIT
/*
 * dvb device operation class (dvb_device.cpp)
 *
 * Copyright (c) 2026 hendecarows
 */


#include "dvb_device.hpp"
#include "runtime_error.hpp"

#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <algorithm>
#include <string>
#include <thread>
#include <unordered_map>

#include <plog/Log.h>

extern "C"
{
#include <libdvbv5/dvb-dev.h>
#include <libdvbv5/dvb-sat.h>
}


namespace BonDriver_LinuxDVB {

int32_t DvbDevice::OpenFrontend(int32_t adapter_nr, int32_t frontend_nr) {
	PLOGV << __func__;

	dvb_device* device = nullptr;
	dvb_open_descriptor* frontend = nullptr;
	auto code = 0;

	// 既に同じfrontend番号を開いている場合
	if (GetFrontend() && GetAdapterNumber() == adapter_nr && GetFrontendNumber() == frontend_nr) {
		PLOGD << "frontend already opened";
		return OpenCode::AlreadyOpen;
	}

	try {
		// dvb_deviceを取得
		device = dvb_dev_alloc();
		if (!device) {
			code = -ENODATA;
			throw RuntimeError("dvb_dev_alloc() failed", code);
		}

		// libdvbv5のログ設定
		if (GetDvbLogLevel()) {
			dvb_dev_set_log(device, GetDvbLogLevel(), dvb_logger);
		} else {
			dvb_dev_set_log(device, GetDvbLogLevel(), dvb_nologger);
		}

		// DVBデバイス検索
		code = dvb_dev_find(device, nullptr, nullptr);
		if (code) {
			throw RuntimeError("dvb_dev_find() failed", code);
		}

		// frontendデバイスの設定
		auto list = dvb_dev_seek_by_adapter(device, adapter_nr, frontend_nr, DVB_DEVICE_FRONTEND);
		if (!list) {
			code = -EINVAL;
			throw RuntimeError("dvb_dev_seek_by_adapter(frontend) failed", code);
		}

		// libdvbv5の手順で開く
		frontend = dvb_dev_open(device, list->sysname, O_RDWR);
		PLOGD << "dvb_dev_open: " << list->path;
		if (!frontend) {
			code = -errno;
			throw RuntimeError("dvb_dev_open(frontend) failed", code);
		}

		// FD_CLOEXEC フラグの付加
		auto fd = dvb_dev_get_fd(frontend);
		if (fd == -1) {
			throw RuntimeError("dvb_dev_get_fd(frontend) failed");
		}
		code = SetCloseOnExec(fd);
		if (code < 0) {
			throw RuntimeError("SetCloseOnExec(frontend) failed", code);
		}

		// countryコードの設定
		auto country = GetCountryCode().empty() ? nullptr : GetCountryCode().c_str();
		code = dvb_fe_set_default_country(device->fe_parms, country);
		if (code) {
			throw RuntimeError("dvb_fe_set_default_country() failed", code);
		}

		device_ = device;
		frontend_ = frontend;
		adapter_nr_ = adapter_nr;
		frontend_nr_ = frontend_nr;
	} catch (const std::exception& e) {
		PLOGE << e.what();

		if (frontend) {
			dvb_dev_close(frontend);
		}

		if (device) {
			dvb_dev_free(device);
		}
	}

	return code;
}

int32_t DvbDevice::OpenDemux(int32_t demux_nr, int32_t dvr_nr)
{
	PLOGV << __func__;

	dvb_open_descriptor* demux = nullptr;
	dvb_open_descriptor* dvr = nullptr;
	auto code = 0;

	// 既に同じdemux番号とdvr番号を開いている場合
	if (GetDemux() && GetDvr()) {
		if (GetDemuxNumber() == demux_nr && GetDvrNumber() == dvr_nr) {
			PLOGD << "demux and dvr already opened";
			return OpenCode::AlreadyOpen;
		}
	}

	if (!GetDevice()) {
		PLOGD << "no such dvb device";
		return -ENODEV;
	}

	try {
		// demuxデバイスのオープン
		auto list1 = dvb_dev_seek_by_adapter(GetDevice(), GetAdapterNumber(), demux_nr, DVB_DEVICE_DEMUX);
		if (!list1) {
			code = -EINVAL;
			throw RuntimeError("dvb_dev_seek_by_adapter(demux) failed", code);
		}

		demux = dvb_dev_open(GetDevice(), list1->sysname, O_RDWR);
		PLOGD << "dvb_dev_open: " << list1->path;
		if (!demux) {
			code = -errno;
			throw RuntimeError("dvb_dev_open(demux) failed", code);
		}

		// FD_CLOEXEC フラグの付加
		auto fd1 = dvb_dev_get_fd(demux);
		if (fd1 == -1) {
			throw RuntimeError("dvb_dev_get_fd(demux) failed");
		}
		code = SetCloseOnExec(fd1);
		if (code < 0) {
			throw RuntimeError("SetCloseOnExec(demux) failed", code);
		}

		// demuxデバイスのリングバッファサイズの設定
		code = dvb_dev_set_bufsize(demux, GetBufferSize());
		if (code) {
			throw RuntimeError("dvb_dev_set_bufsize(demux) failed", code);
		}

		// PIDフィルタを全PID出力に設定
		code = dvb_dev_dmx_set_pesfilter(demux, 0x2000, DMX_PES_OTHER, DMX_OUT_TS_TAP, 0);
		if (code) {
			throw RuntimeError("dvb_dev_dmx_set_pesfilter(demux) failed", code);
		}

		// dvrデバイスのオープン
		auto list2 = dvb_dev_seek_by_adapter(GetDevice(), GetAdapterNumber(), dvr_nr, DVB_DEVICE_DVR);
		if (!list2) {
			code = -EINVAL;
			throw RuntimeError("dvb_dev_seek_by_adapter(dvr) failed", code);
		}

		dvr = dvb_dev_open(GetDevice(), list2->sysname, O_RDONLY | O_NONBLOCK);
		PLOGD << "dvb_dev_open: " << list2->path;
		if (!dvr) {
			code = -errno;
			throw RuntimeError("dvb_dev_open(dvr) failed", code);
		}

		// FD_CLOEXEC フラグの付加
		auto fd2 = dvb_dev_get_fd(dvr);
		if (fd2 == -1) {
			throw RuntimeError("dvb_dev_get_fd(dvr) failed");
		}
		code = SetCloseOnExec(fd2);
		if (code < 0) {
			throw RuntimeError("SetCloseOnExec(dvr) failed", code);
		}

		demux_ = demux;
		dvr_ = dvr;
		demux_nr_ = demux_nr;
		dvr_nr_ = dvr_nr;
		temp_buf_.clear();
		new_buf_.clear();
		has_dvr_ = true;
	} catch (const std::exception& e) {
		PLOGE << e.what();

		if (dvr) {
			dvb_dev_close(dvr);
		}

		if (demux) {
			dvb_dev_dmx_stop(demux);
			dvb_dev_close(demux);
		}
	}

	return code;
}

void DvbDevice::CloseDemux() {
	PLOGV << __func__;

	has_dvr_ = false;

	if (demux_) {
		dvb_dev_dmx_stop(demux_);
		dvb_dev_close(demux_);
	}

	if (dvr_) {
		dvb_dev_close(dvr_);
	}

	demux_ = nullptr;
	dvr_ = nullptr;
	demux_nr_ = -1;
	dvr_nr_ = -1;
}

void DvbDevice::CloseFrontend() {
	PLOGV << __func__;

	if (frontend_) {
		dvb_dev_close(frontend_);
	}

	if (device_) {
		dvb_dev_free(device_);
	}

	frontend_ = nullptr;
	device_ = nullptr;
	frontend_nr_ = -1;
	adapter_nr_ = -1;
}

void DvbDevice::CloseDevice()
{
	PLOGV << __func__;

	SetLnbPower(0);
	CloseDemux();
	CloseFrontend();
}

int32_t DvbDevice::SetLnbPower(int32_t lnb_power_mode)
{
	PLOGV << __func__;

	auto code = 0;
	auto on = 0;
	auto v18 = 0;
	switch (lnb_power_mode) {
	case 0:	// OFF
		on = 0;
		v18 = 0;
		break;
	case 1: // 13V
		on = 1;
		v18 = 0;
		break;
	case 2: // 18V
		on = 1;
		v18 = 1;
		break;
	default:
		PLOGE << "lnb power mode error = " << lnb_power_mode;
		return -EINVAL;
	}

	if (!GetFeParms()) {
		code = -ENODEV;
	} else if (lnb_power_mode_ != lnb_power_mode) {
		code = dvb_fe_sec_voltage(GetFeParms(), on, v18);

		if (code) {
			PLOGE << "dvb_fe_sec_voltage(on=" << on << ", v18=" << v18 << ") failed code = " << code;
		} else {
			PLOGD << "dvb_fe_sec_voltage(on=" << on << ", v18=" << v18 << ") code = " << code;
			lnb_power_mode_ = lnb_power_mode;
		}
	}

	return code;
}

float DvbDevice::GetCNR() const
{
	auto code = 0;
	uint32_t cnr = 0;

	if (!has_dvr_) {
		return 0.0f;
	}

	code = dvb_fe_get_stats(GetFeParms());
	if (code) {
		return 0.0f;
	}

	code = dvb_fe_retrieve_stats(GetFeParms(), DTV_STAT_CNR, &cnr);
	if (code) {
		return 0.0f;
	}

	return static_cast<float>(cnr / 1000.0f);
}

int32_t DvbDevice::SetDeliverySystem(fe_delivery_system system) const
{
	PLOGV << __func__;

	auto code = 0;

	if (!GetFeParms()) {
		PLOGD << "no such dvb frontend device";
		return -ENODEV;
	}

	code = dvb_set_compat_delivery_system(GetFeParms(), system);
	if (code) {
		PLOGE << "dvb_set_compat_delivery_system() failed code = " << code;
		return code;
	}
	PLOGD << "dvb_set_compat_delivery_system: " << system;

	return code;
}

bool DvbDevice::SetFrequency(fe_delivery_system system, uint32_t frequency, uint32_t stream_id) const
{
	PLOGV << __func__;

	auto code = 0;

	if (!GetFeParms()) {
		PLOGD << "no such dvb frontend device";
		return -ENODEV;
	}

	PLOGD << "fe_delivery_system = " << system;
	PLOGD << "frequency = " << frequency;
	PLOGD << "stream_id = " << stream_id;

	switch (system) {
	case SYS_ISDBT:
		dvb_fe_store_parm(GetFeParms(), DTV_FREQUENCY, frequency);
		dvb_fe_store_parm(GetFeParms(), DTV_BANDWIDTH_HZ, GetBandwidthHz(system));
		dvb_fe_store_parm(GetFeParms(), DTV_ISDBT_PARTIAL_RECEPTION, 0);
		dvb_fe_store_parm(GetFeParms(), DTV_ISDBT_SOUND_BROADCASTING, 0);
		dvb_fe_store_parm(GetFeParms(), DTV_ISDBT_LAYER_ENABLED, 0x07);
		break;
	case SYS_ISDBS:
		GetFeParms()->lnb = nullptr;
		dvb_fe_store_parm(GetFeParms(), DTV_FREQUENCY, frequency);
		dvb_fe_store_parm(GetFeParms(), DTV_STREAM_ID, stream_id);
		break;
	case SYS_DVBC_ANNEX_A:
	case SYS_DVBC_ANNEX_C:
	case SYS_ISDBC:
		dvb_fe_store_parm(GetFeParms(), DTV_FREQUENCY, frequency);
		dvb_fe_store_parm(GetFeParms(), DTV_MODULATION, QAM_AUTO);
		dvb_fe_store_parm(GetFeParms(), DTV_INVERSION, INVERSION_AUTO);
		dvb_fe_store_parm(GetFeParms(), DTV_SYMBOL_RATE, GetSymbolRateSps(system));
		break;
	default:
		code = -EINVAL;
		PLOGE << "delivery system error = " << system << " code = " << code;
		return code;
	}

	code = dvb_fe_set_parms(GetFeParms());
	if (code) {
		PLOGE << "dvb_fe_set_parms() failed code = " << code;
		return code;
	}

	return code;
}

int32_t DvbDevice::GetFrontendStatus(uint32_t *pstatus, bool *plock) const
{
	PLOGV << __func__;

	auto code = 0;
	uint32_t status = 0;
	auto lock = false;

	if (!GetFeParms()) {
		PLOGD << "no such dvb frontend device";
		return -ENODEV;
	}

	code = dvb_fe_get_stats(GetFeParms());
	if (code) {
		PLOGE << "dvb_fe_get_stats failed code = " << code;
		return code;
	}

	code = dvb_fe_retrieve_stats(GetFeParms(), DTV_STATUS, &status);
	if (code) {
		PLOGE << "dvb_fe_retrieve_stats failed code = " << code;
		return code;
	}
	PLOGD << "dvb_fe_retrieve_stats: status = " << std::hex << status << std::dec;

	if (status & FE_HAS_LOCK) {
		lock = true;
	}

	if (pstatus) {
		*pstatus = status;
	}

	if (plock) {
		*plock = lock;
	}

	return code;
}

int32_t DvbDevice::GetDvrStatus(int32_t timeout, int32_t *pstatus) const
{
	auto code = 0;
	if (!has_dvr_) {
		PLOGD << "no such dvb drv device";
		return -ENODEV;
	}

	pollfd fd = {
		.fd = dvb_dev_get_fd(GetDvr()),
		.events = POLLIN,
	};

	code = poll(&fd, 1, timeout);
	if (pstatus) {
		*pstatus = fd.revents;
	}
	if (code > 0) {
		if (fd.revents & POLLIN) {
			return 0;
		} else if (fd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
			PLOGD << "poll error events = " << fd.revents;
			return -EBADFD;
		} else {
			PLOGD << "poll no events = " << fd.revents;
			return -EAGAIN;
		}
	} else if (code == 0) {
		PLOGD << "poll timeout";
		return -ETIMEDOUT;
	} else {
		PLOGD << "poll error code = " << -errno;
		return -errno;
	}
}

ssize_t DvbDevice::ReadStream(void *buf, size_t size)
{
	if (!buf || size == 0) {
		return -EINVAL;
	}

	if (!has_dvr_) {
		PLOGD << "no such dvb drv device";
		return -ENODEV;
	}

	auto code = GetDvrStatus(GetTimeoutRead(), nullptr);
	if (code) {
		return code;
	}

	ssize_t count = 0;
	if (GetTsmfMode()) {
		// TSMFを分離する
		if (new_buf_.size() > size) {
			// 前回の残りデータを先に処理
			std::copy(new_buf_.begin(), new_buf_.begin() + size, static_cast<uint8_t*>(buf));
			new_buf_.erase(new_buf_.begin(), new_buf_.begin() + size);
			return static_cast<ssize_t>(size);
		}

		count = dvb_dev_read(GetDvr(), temp_buf_.data(), temp_buf_.size());
#ifdef READ_COUNT
		PLOGV << "read count = " << count;
#endif
		if (count > 0) {
			tsmf_parser_.ParseTsBuffer(temp_buf_.data(), count, new_buf_, GetTsmfNullMode());
			auto copy_size = std::min(size, new_buf_.size());
			std::copy(new_buf_.begin(), new_buf_.begin() + copy_size, static_cast<uint8_t*>(buf));
			new_buf_.erase(new_buf_.begin(), new_buf_.begin() + copy_size);
			count = static_cast<ssize_t>(copy_size);
#ifdef READ_COUNT
			PLOGV << "tsmf count = " << count;
#endif
		}
	} else {
		// TSMFを分離しない
		count = dvb_dev_read(GetDvr(), buf, size);
	}

	if (count >= 0) {
		std::this_thread::sleep_for(std::chrono::milliseconds(GetReadInterval()));
	}

	return count;
}

fe_delivery_system DvbDevice::GetDeliverySystem(const std::string& sys_str) const
{
	static const std::unordered_map<std::string, fe_delivery_system> DeliverySystems{
		{"ISDB-T", SYS_ISDBT},
		{"ISDB-S", SYS_ISDBS},
		{"ISDB-C", SYS_ISDBC},
		{"DVB-CA", SYS_DVBC_ANNEX_A},
		{"DVB-CB", SYS_DVBC_ANNEX_B},
		{"DVB-CC", SYS_DVBC_ANNEX_C},
	};

	if (DeliverySystems.count(sys_str)) {
		return DeliverySystems.at(sys_str);
	} else {
		return SYS_UNDEFINED;
	}
}

uint32_t DvbDevice::GetFrequency(fe_delivery_system system, int32_t freq_number, int32_t round_mode) const
{
	uint32_t unit = 1;
	switch (round_mode) {
	case 0:
		// 四捨五入しない (473,142,857Hz)
		unit = 1;
		break;
	case 1:
		// kHz単位になる様に四捨五入する (473,143,000Hz)
		unit = 1000;
		break;
	case 2:
		// MHz単位になる様に四捨五入した値を返す (473,000,000Hz)
		unit = 1000000;
		break;
	default:
		// Hz単位の周波数 473,142,857Hz
		unit = 1;
	}

	uint32_t freq = 0;
	if (system == SYS_ISDBS) {
		// ISDB-Sの場合はkHz単位
		if (unit > 1) {
			unit /= 1000;
		}
		if (freq_number >= GetFrequencyLimitkHz()) {
			// 周波数番号が指定した値より大きい場合はkHz単位の周波数を直接指定しているものとみなす
			freq = freq_number;
		} else {
			freq = GetFrequencySIFkHz(freq_number);
		}
	} else {
		// ISDB-TはHz単位で返す
		if (freq_number >= GetFrequencyLimitkHz()) {
			// 周波数番号が指定した値より大きい場合はkHz単位の周波数を直接指定しているものとみなす
			freq = freq_number * 1000;
		} else {
			freq = GetFrequencyTHz(freq_number);
		}
	}

	if (unit <= 1) {
		return freq;
	}

	// (値 + 単位の半分) / 単位 * 単位  によって四捨五入
	return ((freq + (unit / 2)) / unit) * unit;
}

void DvbDevice::SetTsmfConfig(int32_t mode, int32_t ts_number, int32_t null_mode)
{
	if (null_mode) {
		tsmf_null_mode_ = 1;
	} else {
		tsmf_null_mode_ = 0;
	}

	if (mode && (ts_number >= 1 && ts_number <= 15)) {
		// TSMF分離する
		tsmf_mode_ = 1;
		tsmf_ts_number_ = ts_number;
		tsmf_parser_.SetTSID(0xffff, ts_number - 1, TRUE);
		temp_buf_.resize(GetBufferSize());
	} else {
		// TSMF分離しない
		tsmf_mode_ = 0;
		tsmf_ts_number_ = 0;
		tsmf_parser_.Disable();
	}
}

int32_t DvbDevice::SetCloseOnExec(int32_t fd) const
{
	if (fd < 0) {
		return -EINVAL;
	}

	auto flags = fcntl(fd, F_GETFD);
	if (flags == -1) {
		return -errno;
	}

	auto code = fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
	if (code == -1) {
		return -errno;
	}

	return 0;	
}

uint32_t DvbDevice::GetFrequencySkHz(int32_t ch) const
{
	// ISDB-Sの中心周波数をkHz単位で返す

	uint32_t freq = 11727480; // デフォルト値
	if (ch < 12) {
		freq = 11727480 + 38360 * ch; // BS1-23(奇数)
	} else if (ch < 24) {
		freq = 12291000 + 40000 * (ch - 12); // ND2-24(偶数)
	} else if (ch < 36) {
		freq = 15930000 + 40000 * (ch - 24);
	} else if (ch < 48) {
		freq = 11746660 + 38360 * (ch - 36); // BS2-24(偶数)
	} else if (ch < 61) {
		freq = 12231000 + 40000 * (ch - 48); // ND25, ND1-23(奇数)
	}

	return freq;
}

uint32_t DvbDevice::GetFrequencySIFkHz(int32_t ch) const
{
	// ISDB-SのIF帯中心周波数をkHz単位で返す

	uint32_t freq = 1049480; // デフォルト値
	if (ch < 12) {
		freq = 1049480 + 38360 * ch; // BS1-23(奇数)
	} else if (ch < 24) {
		freq = 1613000 + 40000 * (ch - 12); // ND2-24(偶数)
	} else if (ch < 36) {
		freq = 1593000 + 40000 * (ch - 24);
	} else if (ch < 48) {
		freq = 2241660 + 38360 * (ch - 36); // BS2-24(偶数)
	} else if (ch < 61) {
		freq = 2726000 + 40000 * (ch - 48); // ND25, ND1-23(奇数)
	}

	return freq;
}

uint32_t DvbDevice::GetFrequencyTHz(int32_t ch) const
{
	// ISDB-Tの周波数をHz単位で返す

	uint32_t freq = 93142857; // デフォルト値
	if (ch < 12) {
		freq = 93142857 + 6000000 * ch;
	} else if (ch < 17) {
		freq = 167142857 + 6000000 * (ch - 12);
	} else if (ch < 63) {
		freq = 195142857 + 6000000 * (ch - 17);
	} else if (ch < 113) {
		freq = 473142857 + 6000000 * (ch - 63);
	}

	return freq;
}

uint32_t DvbDevice::GetBandwidthHz(fe_delivery_system system) const
{
	uint32_t value = 0;

	switch (system) {
	case SYS_ISDBT:
		value = 6000000;
		break;
	default:
		break;
	}

	return value;
}

uint32_t DvbDevice::GetSymbolRateSps(fe_delivery_system system) const
{
	uint32_t value = 0;

	switch (system) {
	case SYS_DVBC_ANNEX_A:
	case SYS_DVBC_ANNEX_C:
	case SYS_ISDBC:
		value = 5274000;
		break;
	default:
		break;
	}

	return value;
}

void DvbDevice::dvb_logger(int level, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);

	auto len = std::strlen(fmt);
	if (len > 0 && fmt[len - 1] != '\n') {
		std::fprintf(stderr, "\n");
	}
	std::fflush(stderr);
}

} // namespace BonDriver_LinuxDVB