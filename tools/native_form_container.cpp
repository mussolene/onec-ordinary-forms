// Упаковка штатного потока Save и отдельного модуля, без кодеков формы.
#include "oof/storage/form_bin_container.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <stdexcept>

namespace {
std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    constexpr std::uintmax_t limit = 64 * 1024 * 1024;
    if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("Требуется обычный входной файл");
    }
    const auto size = std::filesystem::file_size(path);
    if (size > limit) throw std::runtime_error("Входной файл превышает 64 МиБ");
    std::ifstream input(path, std::ios::binary);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!input || (size && !input.read(reinterpret_cast<char*>(bytes.data()), size))) {
        throw std::runtime_error("Не удалось прочитать входной файл");
    }
    return bytes;
}
}  // namespace

namespace {
std::vector<std::uint8_t> module_text(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> result;
    std::size_t offset = bytes.size() >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf ? 3 : 0;
    for (; offset < bytes.size(); ++offset) {
        if (bytes[offset] == '\r' && offset + 1 < bytes.size() && bytes[offset + 1] == '\n') continue;
        result.push_back(bytes[offset]);
    }
    return result;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: native_form_container form.utf8 Module.bsl Form.bin\n";
        return 2;
    }
    try {
        if (std::string_view(argv[1]) == "--verify-module") {
            const auto container = oof::storage::formbin::parse_container(read_file(argv[2]));
            const auto expected = module_text(read_file(argv[3]));
            std::size_t found = 0;
            for (const auto& file : container.files) {
                if (file.name != "module") continue;
                if (module_text(file.payload) != expected) throw std::runtime_error("Изменился модуль формы");
                ++found;
            }
            if (found != 1) throw std::runtime_error("Не найден единственный модуль формы");
            std::cout << "module_equal=true\n";
            return 0;
        }
        const std::filesystem::path output_path(argv[3]);
        if (std::filesystem::exists(output_path) || std::filesystem::is_symlink(output_path)) {
            throw std::runtime_error("Выходной файл уже существует");
        }
        oof::storage::formbin::OneCContainer container;
        container.files.push_back({"form", 0, 0, read_file(argv[1])});
        container.files.push_back({"module", 0, 0, read_file(argv[2])});
        const auto bytes = oof::storage::formbin::serialize_container(container);
        const int descriptor = ::open(output_path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (descriptor < 0) throw std::runtime_error("Не удалось создать новый контейнер");
        struct FileOwner {
            int descriptor;
            ~FileOwner() { ::close(descriptor); }
        } owner{descriptor};
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto written = ::write(descriptor, bytes.data() + offset, bytes.size() - offset);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) throw std::runtime_error("Не удалось записать контейнер");
            offset += static_cast<std::size_t>(written);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
