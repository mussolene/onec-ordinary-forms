#include "oof/form_bin.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oof/diagnostic.hpp"
#include "oof/source/form_xml.hpp"
#include "oof/storage/form_bin_container.hpp"
#include "oof/storage/form_stream.hpp"
#include "oof/storage/list_stream.hpp"

namespace oof {
namespace {

constexpr std::array<std::uint8_t, 3> utf8_bom{0xef, 0xbb, 0xbf};

Diagnostic diagnostic(
    std::string code,
    std::string path,
    std::string expected,
    std::string actual,
    std::string message) {
    return Diagnostic{
        std::move(code),
        DiagnosticSeverity::error,
        {},
        std::move(path),
        {},
        std::move(expected),
        std::move(actual),
        std::move(message),
    };
}

std::string utf8_payload(const std::vector<std::uint8_t>& bytes) {
    std::size_t offset = 0;
    if (bytes.size() >= utf8_bom.size() &&
        std::equal(utf8_bom.begin(), utf8_bom.end(), bytes.begin())) {
        offset = utf8_bom.size();
    }
    return std::string(
        bytes.begin() + static_cast<std::ptrdiff_t>(offset),
        bytes.end());
}

bool valid_module_utf8(std::string_view text) {
    try {
        std::size_t offset = 0;
        while (offset < text.size()) {
            (void)storage::formbin::detail::read_utf8_code_point(text, offset);
        }
        return true;
    } catch (const std::runtime_error&) {
        return false;
    }
}

std::vector<std::uint8_t> bom_payload(std::string_view text) {
    std::vector<std::uint8_t> bytes(utf8_bom.begin(), utf8_bom.end());
    bytes.insert(bytes.end(), text.begin(), text.end());
    return bytes;
}

std::string canonical_module_text(std::string_view text, bool platform_crlf) {
    const std::string_view signature(reinterpret_cast<const char*>(utf8_bom.data()), utf8_bom.size());
    while (text.starts_with(signature)) text.remove_prefix(signature.size());
    std::string normalized;
    normalized.reserve(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '\r' && index + 1 < text.size() && text[index + 1] == '\n') {
            normalized.append(platform_crlf ? "\r\n" : "\n");
            ++index;
        } else if (character == '\n') {
            normalized.append(platform_crlf ? "\r\n" : "\n");
        } else {
            normalized.push_back(character);
        }
    }
    return normalized;
}

}  // namespace

Result<model::OrdinaryFormDocument> load_form_bin(
    std::span<const std::uint8_t> bytes,
    std::string_view form_name,
    std::shared_ptr<const MetadataContext> metadata_context) {
    try {
        const storage::formbin::OneCContainer container =
            storage::formbin::parse_container({bytes.begin(), bytes.end()});
        const storage::formbin::OneCContainerFile* form_file = nullptr;
        const storage::formbin::OneCContainerFile* module_file = nullptr;
        Diagnostics diagnostics;
        for (const auto& file : container.files) {
            const auto** target = file.name == "form"
                                      ? &form_file
                                      : file.name == "module" ? &module_file : nullptr;
            if (target == nullptr) {
                diagnostics.push_back(diagnostic(
                    "OOF1202",
                    "Form.bin/" + file.name,
                    "logical file form or module",
                    file.name,
                    "Form.bin contains an unsupported logical file"));
                continue;
            }
            if (*target != nullptr) {
                diagnostics.push_back(diagnostic(
                    "OOF1202",
                    "Form.bin/" + file.name,
                    "one logical file",
                    "duplicate",
                    "Form.bin contains a duplicate logical file"));
                continue;
            }
            *target = &file;
        }
        if (form_file == nullptr || module_file == nullptr) {
            diagnostics.push_back(diagnostic(
                "OOF1201",
                "Form.bin",
                "exactly form and module logical files",
                std::to_string(container.files.size()) + " files",
                "Form.bin does not contain the product storage pair"));
        }

        const std::string module_text = module_file ? utf8_payload(module_file->payload) : std::string{};
        if (!valid_module_utf8(module_text)) {
            diagnostics.push_back(diagnostic(
                "OOF1204", "Form.bin/module", "UTF-8 module text", "invalid UTF-8",
                "Form.bin module contains invalid UTF-8"));
        }
        if (form_file == nullptr) return Result<model::OrdinaryFormDocument>::failure(std::move(diagnostics));

        storage::list_stream::ListValue payload;
        try {
            payload = storage::list_stream::parse(utf8_payload(form_file->payload));
        } catch (const std::exception& error) {
            diagnostics.push_back(diagnostic(
                "OOF1203",
                "Form.bin/form",
                "ordinary-form list stream",
                {},
                error.what()));
            return Result<model::OrdinaryFormDocument>::failure(std::move(diagnostics));
        }
        auto decoded = storage::form_stream::decode_document(payload, form_name, std::move(metadata_context));
        if (!decoded || !diagnostics.empty()) {
            diagnostics.insert(diagnostics.end(), decoded.diagnostics().begin(), decoded.diagnostics().end());
            return Result<model::OrdinaryFormDocument>::failure(std::move(diagnostics));
        }
        auto document = decoded.take_value();
        document.set_module(model::FormModule{
            canonical_module_text(module_text, false)});
        const bool normalizable_warnings = std::any_of(decoded.diagnostics().begin(), decoded.diagnostics().end(),
            [](const auto& item) { return item.code == "OOF1140"; }) &&
            std::all_of(decoded.diagnostics().begin(), decoded.diagnostics().end(), [](const auto& item) {
                return item.severity != DiagnosticSeverity::warning || item.code == "OOF1140";
            });
        if (!document.reconstruction_complete() && normalizable_warnings) {
            auto normalized = document;
            normalized.set_reconstruction_complete(true);
            const auto encoded = storage::form_stream::encode_document(normalized);
            if (encoded) {
                const auto readback = storage::form_stream::decode_document(
                    encoded.value(), form_name, normalized.metadata_context());
                if (readback && readback.value().reconstruction_complete()) {
                    const auto before_xml = source::serialize_form_xml(normalized);
                    const auto after_xml = source::serialize_form_xml(readback.value());
                    bool assets_equal = normalized.assets().size() == readback.value().assets().size();
                    std::set<std::string> before_paths;
                    std::map<std::string, const model::PictureAsset*> after_assets;
                    for (const auto& asset : readback.value().assets())
                        if (!after_assets.emplace(asset.relative_path, &asset).second) assets_equal = false;
                    for (const auto& asset : normalized.assets()) {
                        if (!before_paths.insert(asset.relative_path).second) assets_equal = false;
                        const auto found = after_assets.find(asset.relative_path);
                        if (found == after_assets.end() || found->second->format != asset.format ||
                            found->second->bytes != asset.bytes || found->second->transparent != asset.transparent ||
                            found->second->transparent_x != asset.transparent_x ||
                            found->second->transparent_y != asset.transparent_y || found->second->uuid != asset.uuid)
                            assets_equal = false;
                    }
                    if (before_xml && after_xml && before_xml.value() == after_xml.value() && assets_equal)
                        document.set_reconstruction_complete(true);
                }
            }
        }
        return Result<model::OrdinaryFormDocument>::success(
            std::move(document), decoded.diagnostics());
    } catch (const std::exception& error) {
        return Result<model::OrdinaryFormDocument>::failure({diagnostic(
            "OOF1200",
            "Form.bin",
            "valid 1C container",
            {},
            error.what())});
    }
}

Result<std::vector<std::uint8_t>> save_form_bin(
    const model::OrdinaryFormDocument& document) {
    try {
        if (!valid_module_utf8(document.module().text)) {
            return Result<std::vector<std::uint8_t>>::failure({diagnostic(
                "OOF1204", "Form.bin/module", "UTF-8 module text", "invalid UTF-8",
                "Module text contains invalid UTF-8")});
        }
        auto encoded = storage::form_stream::encode_document(document);
        if (!encoded) {
            return Result<std::vector<std::uint8_t>>::failure(encoded.diagnostics());
        }
        const std::string form_text = storage::list_stream::dump_listout(encoded.value());
        storage::formbin::OneCContainer container;
        container.block_size = storage::formbin::container_block_size;
        container.files.push_back({"form", 0, 0, bom_payload(form_text)});
        const std::string module_text = canonical_module_text(document.module().text, true);
        container.files.push_back({"module", 0, 0, bom_payload(module_text)});
        auto bytes = storage::formbin::serialize_container(container);

        const auto verified = load_form_bin(bytes, document.form().name, document.metadata_context());
        if (!verified) {
            return Result<std::vector<std::uint8_t>>::failure(verified.diagnostics());
        }
        if (!verified.value().reconstruction_complete()) {
            auto diagnostics = verified.diagnostics();
            diagnostics.push_back(diagnostic("OOF1140", "Form.bin/form", "complete named model", "incomplete readback",
                "The writer produced a form that cannot be read completely. No Form.bin was returned."));
            return Result<std::vector<std::uint8_t>>::failure(std::move(diagnostics));
        }
        return Result<std::vector<std::uint8_t>>::success(
            std::move(bytes), encoded.diagnostics());
    } catch (const std::exception& error) {
        return Result<std::vector<std::uint8_t>>::failure({diagnostic(
            "OOF1200",
            "Form.bin",
            "encodable ordinary-form document",
            {},
            error.what())});
    }
}

}  // namespace oof
