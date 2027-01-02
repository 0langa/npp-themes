#pragma once

#include <map>
#include <optional>
#include <string>

#include "core/NativeOption.h"
#include "host/HostDialogs.h"

namespace nppthemes {

/// Reads and writes `NativeOption`s. Values are numbers: 0 or 1 for toggles, the index for choices and lists.
class NativeOptions {
  public:
    explicit NativeOptions(HostDialogs& dialogs) : dialogs_(dialogs) {}

    /// Empty when this version of Notepad++ does not have the option.
    [[nodiscard]] std::optional<int> value(const NativeOption& option);
    bool setValue(const NativeOption& option, int value);
    [[nodiscard]] std::optional<std::wstring> text(const NativeOption& option);
    bool setText(const NativeOption& option, const std::wstring& value);

    /// All current values, to save a layout or to put everything back later.
    [[nodiscard]] std::map<std::string, std::string> snapshot();
    void restore(const std::map<std::string, std::string>& values);

  private:
    HostDialogs& dialogs_;
};

} // namespace nppthemes
