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

std::string utf8_payload(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return {};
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

Result<model::OrdinaryFormDocument> load_form_stream(
    std::span<const std::uint8_t> bytes,
    std::string_view form_name,
    std::shared_ptr<const MetadataContext> metadata_context) {
    try {
        storage::list_stream::ListValue payload;
        try {
            payload = storage::list_stream::parse(utf8_payload(bytes));
        } catch (const std::exception& error) {
            return Result<model::OrdinaryFormDocument>::failure({diagnostic(
                "OOF1203", "Form.bin/form", "ordinary-form list stream", {}, error.what())});
        }
        auto decoded = storage::form_stream::decode_document(payload, form_name, std::move(metadata_context));
        if (!decoded) return decoded;
        auto document = decoded.take_value();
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
            "decodable ordinary-form stream",
            {},
            error.what())});
    }
}

Result<model::FormModule> load_form_module(std::span<const std::uint8_t> bytes) {
    const auto text = utf8_payload(bytes);
    if (!valid_module_utf8(text)) {
        return Result<model::FormModule>::failure({diagnostic(
            "OOF1204", "Form.bin/module", "UTF-8 module text", "invalid UTF-8",
            "Form.bin module contains invalid UTF-8")});
    }
    return Result<model::FormModule>::success(model::FormModule{canonical_module_text(text, false)});
}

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

        const auto module_bytes = module_file ? std::span<const std::uint8_t>{module_file->payload}
                                              : std::span<const std::uint8_t>{};
        auto module = load_form_module(module_bytes);
        if (!module) diagnostics.insert(diagnostics.end(), module.diagnostics().begin(), module.diagnostics().end());
        if (form_file == nullptr) return Result<model::OrdinaryFormDocument>::failure(std::move(diagnostics));

        auto decoded = load_form_stream(form_file->payload, form_name, std::move(metadata_context));
        if (!decoded || !diagnostics.empty()) {
            diagnostics.insert(diagnostics.end(), decoded.diagnostics().begin(), decoded.diagnostics().end());
            return Result<model::OrdinaryFormDocument>::failure(std::move(diagnostics));
        }
        decoded.value().set_module(module.take_value());
        return decoded;
    } catch (const std::exception& error) {
        return Result<model::OrdinaryFormDocument>::failure({diagnostic(
            "OOF1200", "Form.bin", "valid 1C container", {}, error.what())});
    }
}

Result<std::vector<std::uint8_t>> save_form_stream(const model::OrdinaryFormDocument& document) {
    try {
        auto encoded = storage::form_stream::encode_document(document);
        if (!encoded) {
            return Result<std::vector<std::uint8_t>>::failure(encoded.diagnostics());
        }
        auto bytes = bom_payload(storage::list_stream::dump_listout(encoded.value()));
        const auto verified = load_form_stream(bytes, document.form().name, document.metadata_context());
        if (!verified) {
            return Result<std::vector<std::uint8_t>>::failure(verified.diagnostics());
        }
        if (!verified.value().reconstruction_complete()) {
            auto diagnostics = verified.diagnostics();
            diagnostics.push_back(diagnostic("OOF1140", "Form.bin/form", "complete named model", "incomplete readback",
                "The writer produced a form that cannot be read completely. No form stream was returned."));
            return Result<std::vector<std::uint8_t>>::failure(std::move(diagnostics));
        }
        return Result<std::vector<std::uint8_t>>::success(std::move(bytes), encoded.diagnostics());
    } catch (const std::exception& error) {
        return Result<std::vector<std::uint8_t>>::failure({diagnostic(
            "OOF1200", "Form.bin/form", "encodable ordinary-form document", {}, error.what())});
    }
}

Result<std::vector<std::uint8_t>> save_form_module(const model::FormModule& module) {
    if (!valid_module_utf8(module.text)) {
        return Result<std::vector<std::uint8_t>>::failure({diagnostic(
            "OOF1204", "Form.bin/module", "UTF-8 module text", "invalid UTF-8",
            "Module text contains invalid UTF-8")});
    }
    return Result<std::vector<std::uint8_t>>::success(bom_payload(canonical_module_text(module.text, true)));
}

Result<std::vector<std::uint8_t>> save_form_bin(const model::OrdinaryFormDocument& document) {
    try {
        auto module = save_form_module(document.module());
        if (!module) return module;
        auto form = save_form_stream(document);
        if (!form) return form;

        storage::formbin::OneCContainer container;
        container.block_size = storage::formbin::container_block_size;
        container.files.push_back({"form", 0, 0, form.take_value()});
        container.files.push_back({"module", 0, 0, module.take_value()});
        auto bytes = storage::formbin::serialize_container(container);
        // The streams were already checked separately. Verify their container framing.
        (void)storage::formbin::parse_container(bytes);
        return Result<std::vector<std::uint8_t>>::success(std::move(bytes), form.diagnostics());
    } catch (const std::exception& error) {
        return Result<std::vector<std::uint8_t>>::failure({diagnostic(
            "OOF1200", "Form.bin", "encodable ordinary-form document", {}, error.what())});
    }
}

}  // namespace oof
