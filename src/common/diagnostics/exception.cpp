#include "common/diagnostics/exception.h"

#include <common/exception/exception.h>

namespace studio {

Exception::Exception(ErrorCode code, const QString& diagnostic)
    : std::runtime_error(diagnostic.toStdString()), code_(code) {}

QString ErrorInfo::log_text() const {
    QString label;
    switch (domain) {
    case ErrorDomain::Core: label = QStringLiteral("Core"); break;
    case ErrorDomain::Studio: label = QStringLiteral("Studio"); break;
    case ErrorDomain::Unknown: label = QStringLiteral("Unknown"); break;
    }
    if (code) {
        label += ':' + QString::number(*code);
    }
    return '[' + label + "] " + diagnostic;
}

ErrorInfo describe_error(const std::exception& error, ErrorDomain legacy_domain) {
    const QString diagnostic = QString::fromUtf8(error.what());
    if (const auto* core = dynamic_cast<const jocelin::exception::Exception*>(&error)) {
        return {ErrorDomain::Core, static_cast<std::int32_t>(core->code()), diagnostic};
    }
    if (const auto* studio = dynamic_cast<const Exception*>(&error)) {
        return {ErrorDomain::Studio, static_cast<std::int32_t>(studio->code()), diagnostic};
    }
    return {legacy_domain, std::nullopt, diagnostic};
}

ErrorInfo describe_current_error(ErrorDomain legacy_domain, const QString& fallback) {
    try {
        throw;
    } catch (const std::exception& error) {
        return describe_error(error, legacy_domain);
    } catch (...) {
        return {legacy_domain, std::nullopt, fallback};
    }
}

} // namespace studio
