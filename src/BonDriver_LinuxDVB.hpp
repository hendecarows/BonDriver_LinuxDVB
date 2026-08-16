// BonDriver_LinuxDVB.hpp

#pragma once

#include <cstdint>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <string>

#include "IBonDriver2.h"
#include "config.hpp"
#include "char_conv.hpp"
#include "io_queue.hpp"
#include "dvb_device.hpp"

namespace BonDriver_LinuxDVB {

class BonDriver final : public IBonDriver2 {
public:
	explicit BonDriver(config::Config& config);
	~BonDriver();

	// cannot copy
	BonDriver(const BonDriver&) = delete;
	BonDriver& operator=(const BonDriver&) = delete;

	// IBonDriver
	const bool OpenTuner(void) override;
	void CloseTuner(void) override;

	const bool SetChannel(const BYTE bCh) override;
	const float GetSignalLevel(void) override;

	const uint32_t WaitTsStream(const uint32_t dwTimeOut = 0) override;
	const uint32_t GetReadyCount(void) override;

	const bool GetTsStream(BYTE *pDst, uint32_t *pdwSize, uint32_t *pdwRemain) override;
	const bool GetTsStream(BYTE **ppDst, uint32_t *pdwSize, uint32_t *pdwRemain) override;

	void PurgeTsStream(void) override;

	void Release(void) override;

	// IBonDriver2
	const char16_t *GetTunerName(void) override;

	const bool IsTunerOpening(void) override;

	const char16_t *EnumTuningSpace(const uint32_t dwSpace) override;
	const char16_t *EnumChannelName(const uint32_t dwSpace, const uint32_t dwChannel) override;

	const bool SetChannel(const uint32_t dwSpace, const uint32_t dwChannel) override;

	const uint32_t GetCurSpace(void) override;
	const uint32_t GetCurChannel(void) override;

	static BonDriver * GetInstance();

private:
	class Space final {
	public:
		class Channel final {
		public:
			Channel(const std::string& name_u8, const std::u16string& name, int32_t number, int32_t slot);
			~Channel() = default;

			// cannot copy
			Channel(const Channel&) = delete;
			Channel& operator=(const Channel&) = delete;

			// can move
			Channel(Channel&&) = default;
			Channel& operator=(Channel&&) = default;

			const std::string& GetNameUtf8() const { return name_u8_; }
			const std::u16string& GetName() const { return name_; }
			int32_t GetFrequencyNumber() const { return number_; }
			int32_t GetTsidTsmfNumber() const { return tsid_; }
			void Dump() const;

		private:
			std::string name_u8_;
			std::u16string name_;
			int32_t number_;
			int32_t tsid_;
		};

		Space(strutil::CharConv& cv, config::Config::Section& sct);
		~Space() = default;

		// cannot copy
		Space(const Space&) = delete;
		Space& operator=(Space&) = delete;

		// can move
		Space(Space&&) = default;
		Space& operator=(Space&&) = default;

		const std::string& GetNameUtf8() const { return name_u8_; }
		const std::u16string& GetName() const { return name_; }
		const std::string& GetSystem() const { return system_ ;}
		int32_t GetDvbFrontend() const { return dvb_frontend_; }
		int32_t GetDvbDemux() const { return dvb_demux_; }
		int32_t GetDvbDvr() const { return dvb_dvr_; }
		int32_t GetFrequencyMode() const { return frequency_mode_; };
		int32_t GetLnbPowerMode() const { return lnb_power_mode_; };
		int32_t GetSetChannelAttempts() const { return set_channel_attempts_; };
		int32_t GetSetFrequencyAttempts() const { return set_frequency_attempts_; };
		int32_t GetSetFrequencyInterval() const { return set_frequency_interval_; };
		int32_t GetSetDemuxAttempts() const { return set_demux_attempts_; };
		int32_t GetCheckLockAttempts() const { return check_lock_attempts_; };
		int32_t GetCheckLockInterval() const { return check_lock_interval_; };
		int32_t GetTimeoutInitialRead() const { return timeout_initial_read_; }
		int32_t GetTimeoutRead() const { return timeout_read_; }
		int32_t GetReadInterval() const { return read_interval_; };
		int32_t GetTsmfMode() const { return tsmf_mode_; };
		int32_t GetTsmfNullMode() const { return tsmf_null_mode_; };
		const Channel& GetChannel(std::size_t pos) const { return channel_.at(pos); };
		void AddChannel(strutil::CharConv& cv, config::Config::Section& sct, int32_t max_channels);
		void Dump() const;

	private:
		std::string name_u8_;
		std::u16string name_;
		std::string system_;					// 放送方式を示す文字列
		int32_t dvb_frontend_ = -1;				// DVB Frontend番号
		int32_t dvb_demux_ = -1;				// DVB Demux番号
		int32_t dvb_dvr_ = -1;					// DVB DVR番号
		int32_t frequency_mode_ = 0;			// 周波数を丸める単位
		int32_t lnb_power_mode_ = 0;			// LNB電源出力方法
		int32_t set_channel_attempts_ = 1;		// チャンネル変更処理の最大回数
		int32_t set_frequency_attempts_ = 1;	// チャンネル周波数の変更を連続して行う回数
		int32_t set_frequency_interval_ = 0;	// チャンネル周波数の変更を連続して行う場合の待ち時間(ms)
		int32_t set_demux_attempts_ = 1;		// Demux初期化処理を行う回数
		int32_t check_lock_attempts_ = 12;		// チャンネルロックチェック回数
		int32_t check_lock_interval_ = 250;		// チャンネルロックチェック周期
		int32_t timeout_initial_read_ = 2000;	// チャンネル変更後にPOLLINが返るまで待つ時間(ms)
		int32_t timeout_read_ = 500;			// TS読み込み時にPOLLINが返るまで待つ時間(ms)
		int32_t read_interval_ = 20;			// TS読み込み時に無条件で待つ時間(ms)
		int32_t tsmf_mode_ = 0;					// TSMF分離方法
		int32_t tsmf_null_mode_ = 0;			// TSMF分離時Nullパケット削除設定
		std::vector<Channel> channel_;
	};

	class ReadProvider final : public IoQueue::IoProvider {
	public:
		explicit ReadProvider(BonDriver& parent) noexcept : parent_(parent) {}
		~ReadProvider() {}

		bool Start() override;
		void Stop() override;
		bool Do(void *buf, std::size_t& size) override;

	private:
		BonDriver& parent_;
	};

	std::mutex mtx_;
	DvbDevice device_;
	std::u16string name_;
	std::vector<Space> space_;

	std::vector<int32_t> dvb_adapters_;
	int32_t dvb_adapter_nr_ = -1;
	int32_t dvb_frontend_nr_ = -1;
	int32_t dvb_demux_nr_ = -1;
	int32_t dvb_dvr_nr_ = -1;

	std::atomic_uint32_t current_space_ = 0;
	std::atomic_uint32_t current_channel_ = 0;
	std::atomic_int32_t current_lnb_power_mode_ = 0;

	std::unique_ptr<IoQueue> ioq_;
	ReadProvider iorp_;

	static std::mutex instance_mtx_;
	static BonDriver *instance_;

	static void DestroyInstance();
};

} // namespace BonDriver_LinuxDVB
