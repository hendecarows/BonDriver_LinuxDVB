// config.hpp

#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace BonDriver_LinuxDVB {

class Config final {
public:
	class Section final {
	public:
		Section() {}
		~Section() {}

		bool Exists(const std::string& key) const noexcept;
		bool Set(const std::string& key, const std::string& value);
		const std::string& Get(const std::string& key) const;
		std::string GetStr(const std::string& key, const std::string& default_value) const;
		int32_t GetInt(const std::string& key, int32_t default_value) const;
		uint32_t GetUInt(const std::string& key, uint32_t default_value) const;
		int32_t GetIntMinMax(const std::string& key, int32_t default_value, int32_t min_value, int32_t max_value) const;
		uint32_t GetUIntMinMax(const std::string& key, uint32_t default_value, uint32_t min_value, uint32_t max_value) const;
		bool GetIntValues(const std::string& key, std::vector<int32_t>& values) const;

	private:
		std::unordered_map<std::string, std::string> data_;
	};

	Config() {}
	~Config() {}

	bool Load(const std::string& path);
	bool Exists(const std::string& sct) const noexcept;
	const Section& Get(const std::string& sct) const;

private:
	std::unordered_map<std::string, Section> sections_;
};

} // namespace BonDriver_LinuxDVB
