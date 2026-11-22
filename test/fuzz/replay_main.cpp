// Runs a fuzz target on files, without libFuzzer: for scripts/host_test.sh, which builds each target with g++ and this, and replays
// the seeds and the saved crashes (test/fuzz/seeds/TARGET, test/fuzz/crashes/TARGET). Arguments are files or directories.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int main(int argc, char** argv) {
    int runs = 0;
    auto run = [&runs](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f), {}};
        LLVMFuzzerTestOneInput(bytes.data(), bytes.size());
        runs++;
    };
    for (int i = 1; i < argc; i++) {
        const std::filesystem::path p(argv[i]);
        if (std::filesystem::is_directory(p)) {
            for (const auto& e : std::filesystem::directory_iterator(p))
                if (e.is_regular_file()) run(e.path());
        } else if (std::filesystem::exists(p)) {
            run(p);
        }
    }
    std::printf("%d input(s) replayed\n", runs);
    return 0;
}
