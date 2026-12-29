#pragma once

#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

// Command-line options of the form --name value, plus flags with no value.
class Args {
 public:
  Args(int argc, char** argv, std::initializer_list<std::string_view> options,
       std::initializer_list<std::string_view> flags = {}) {
    const auto contains = [](auto list, std::string_view name) {
      for (std::string_view item : list) {
        if (item == name) return true;
      }
      return false;
    };
    for (int i = 1; i < argc; ++i) {
      const std::string name = argv[i];
      if (contains(flags, name)) {
        values_[name] = "";
      } else if (contains(options, name) && i + 1 < argc) {
        values_[name] = argv[++i];
      } else {
        throw std::invalid_argument("unknown or incomplete option: " + name);
      }
    }
  }

  std::optional<std::string> get(const std::string& name) const {
    const auto it = values_.find(name);
    if (it == values_.end()) return std::nullopt;
    return it->second;
  }

  std::string require(const std::string& name) const {
    const auto value = get(name);
    if (!value) throw std::invalid_argument(name + " is required");
    return *value;
  }

  // A whole number from 0 to max.
  std::uint32_t number(const std::string& name, std::uint32_t fallback,
                       std::uint32_t max = UINT32_MAX) const {
    const auto text = get(name);
    if (!text) return fallback;
    std::uint32_t result = 0;
    const char* end = text->data() + text->size();
    const auto [stop, error] = std::from_chars(text->data(), end, result);
    if (error != std::errc{} || stop != end || result > max) {
      throw std::invalid_argument(name + " must be a number up to " +
                                  std::to_string(max));
    }
    return result;
  }

 private:
  std::map<std::string, std::string> values_;
};
