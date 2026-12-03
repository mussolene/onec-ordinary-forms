#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "oof/model/ordinary_form.hpp"
#include "oof/result.hpp"

namespace oof {

enum class FormReadMode { strict, draft };
enum class FormReadRepair { none, choice_by_owner };

[[nodiscard]] Result<model::OrdinaryFormDocument> load_form_stream(
    std::span<const std::uint8_t> bytes,
    std::string_view form_name = "Form",
    std::shared_ptr<const MetadataContext> metadata_context = {},
    FormReadMode mode = FormReadMode::strict);

[[nodiscard]] Result<model::FormModule> load_form_module(
    std::span<const std::uint8_t> bytes);

[[nodiscard]] Result<std::vector<std::uint8_t>> save_form_stream(
    const model::OrdinaryFormDocument& document);

[[nodiscard]] Result<std::vector<std::uint8_t>> save_form_module(
    const model::FormModule& module);

[[nodiscard]] Result<model::OrdinaryFormDocument> load_form_bin(
    std::span<const std::uint8_t> bytes,
    std::string_view form_name = "Form",
    std::shared_ptr<const MetadataContext> metadata_context = {},
    FormReadMode mode = FormReadMode::strict,
    FormReadRepair repair = FormReadRepair::none);

[[nodiscard]] Result<std::vector<std::uint8_t>> save_form_bin(
    const model::OrdinaryFormDocument& document);

}  // namespace oof
