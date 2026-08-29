#pragma once

#include "RedLogicCore/CircuitDocument.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RedLogic
{
    class ComponentRegistry;

    inline constexpr std::string_view KRedLogicFormatIdentifier = "redlogic.circuit";
    inline constexpr std::uint32_t KCurrentRedLogicFormatVersion = 1;

    enum class EPersistenceErrorCode
    {
        JsonSyntax,
        UnsupportedFormat,
        InvalidDocument,
        InputOutput
    };

    struct PersistenceError
    {
        EPersistenceErrorCode Code = EPersistenceErrorCode::InvalidDocument;
        std::string Path;
        std::string Message;

        [[nodiscard]] std::string ToString() const;
        bool operator==(const PersistenceError&) const = default;
    };

    struct DocumentJsonSaveResult
    {
        std::optional<std::string> Json;
        std::vector<PersistenceError> Errors;

        [[nodiscard]] bool Succeeded() const noexcept;
    };

    struct DocumentLoadResult
    {
        std::optional<CircuitDocument> Document;
        std::vector<PersistenceError> Errors;

        [[nodiscard]] bool Succeeded() const noexcept;
    };

    struct DocumentFileSaveResult
    {
        std::vector<PersistenceError> Errors;

        [[nodiscard]] bool Succeeded() const noexcept;
    };

    [[nodiscard]] std::vector<PersistenceError> ValidateRedLogicDocument(
        const CircuitDocument& document, const ComponentRegistry& componentRegistry);
    [[nodiscard]] DocumentJsonSaveResult SerializeRedLogicDocument(
        const CircuitDocument& document, const ComponentRegistry& componentRegistry);
    [[nodiscard]] DocumentLoadResult DeserializeRedLogicDocument(
        std::string_view json, const ComponentRegistry& componentRegistry);
    [[nodiscard]] DocumentFileSaveResult SaveRedLogicDocument(const std::filesystem::path& path,
        const CircuitDocument& document, const ComponentRegistry& componentRegistry);
    [[nodiscard]] DocumentLoadResult LoadRedLogicDocument(
        const std::filesystem::path& path, const ComponentRegistry& componentRegistry);
}
