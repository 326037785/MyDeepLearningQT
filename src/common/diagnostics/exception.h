#pragma once

#include "common/diagnostics/error_code.h"

#include <QString>

#include <optional>
#include <stdexcept>

namespace studio {

class Exception final : public std::runtime_error {
public:
    Exception(ErrorCode code, const QString& diagnostic);
    ErrorCode code() const noexcept { return code_; }

private:
    ErrorCode code_;
};

enum class ErrorDomain { Unknown, Core, Studio };

struct ErrorInfo {
    ErrorDomain domain;
    std::optional<std::int32_t> code;
    QString diagnostic;

    QString log_text() const;
};

ErrorInfo describe_error(const std::exception& error, ErrorDomain legacy_domain = ErrorDomain::Unknown);
// Call from a catch handler to retain standard and non-standard failures.
ErrorInfo describe_current_error(ErrorDomain legacy_domain, const QString& fallback);

} // namespace studio
