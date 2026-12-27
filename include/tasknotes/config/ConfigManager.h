#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/model/Types.h"

#include <string>

namespace tasknotes::config {

// Manages HKCU Registry persistence for UserConfiguration (HKCU\Software\TaskNotes).
class ConfigManager {
public:
    explicit ConfigManager(std::wstring configKeyPath = constants::kConfigRegistryPath);
    ~ConfigManager() = default;

    model::UserConfiguration Load() const;
    bool                     Save(const model::UserConfiguration& config) const;
    bool                     ResetToDefaults() const;

    // Pure helpers (unit-testable without Registry access):
    static model::UserConfiguration Sanitize(const model::UserConfiguration& raw) noexcept;
    static bool                     Equals(const model::UserConfiguration& a,
                                           const model::UserConfiguration& b) noexcept;

private:
    std::wstring configKeyPath_;
};

} // namespace tasknotes::config
