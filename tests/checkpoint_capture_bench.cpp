#include "world/storage/World_Checkpoint.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
static double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

static bool capture(World_Checkpoint& checkpoint, const World_File& world) {
#ifdef OPTICRAFT_BENCH_COPY_BASELINE
    return world.checkpoint([&]{ return checkpoint.start_background(); });
#else
    return world.capture_checkpoint([&](Checkpoint_Region_Sources regions) {
        return checkpoint.start_background(std::move(regions));
    });
#endif
}

// Дописываем неиспользуемый хвост к настоящему OPCR. Содержимое индекса
// не меняется. Пишем байты, а не только resize, чтобы не мерить sparse-файл.
static bool extend_region(const fs::path& path, uintmax_t target_bytes) {
    std::error_code ec;
    const auto size = fs::file_size(path,ec);
    if (ec || size > target_bytes) return false;
    std::vector<char> data(1024*1024,0x5A);
    std::ofstream out(path,std::ios::binary|std::ios::app);
    for (auto left=target_bytes-size; left && out;) {
        const auto n=std::min<uintmax_t>(left,data.size());
        out.write(data.data(),static_cast<std::streamsize>(n));
        left-=n;
    }
    out.close();
    return bool(out) && Durable_File::sync(path);
}

int main() {
    constexpr uintmax_t mib = 1024*1024;
    if (const char* fixture = std::getenv("OPTICRAFT_BENCH_SYNTHETIC_WORLD")) {
        // Использовать только копию тестового мира для игрового A/B.
        World_Checkpoint checkpoint;
        if (!checkpoint.open(fixture)) return 1;
        const World_File world(checkpoint.working()/"world.json");
        fs::path region;
        for (const auto& entry : fs::directory_iterator(checkpoint.working()/"chunks")) {
            if (!entry.is_regular_file() || entry.path().extension()!=".region") continue;
            if (!region.empty()) {
                std::cerr << "Expected one region in the benchmark fixture\n";
                return 2;
            }
            region=entry.path();
        }
        if (region.empty() || !extend_region(region,256*mib) ||
            !world.checkpoint([&]{return checkpoint.commit();})) {
            std::cerr << "Cannot prepare synthetic fixture\n";
            return 2;
        }
        checkpoint.retire_work();
        return 0;
    }

    const auto root=fs::temp_directory_path()/("opticraft-capture-bench-"+std::to_string(Clock::now().time_since_epoch().count()));
    struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root,ec); } } cleanup{root};
    fs::create_directory(root);
    for (const uintmax_t size_mib : {16,128,256}) {
        const auto dir=root/std::to_string(size_mib);
        World_Settings settings;
        Chunk_Block_Grid blocks;
        blocks.fill(Block_Types::Stone);
        const World_File legacy(dir/"world.json");
        if (!legacy.save(settings) || !legacy.save_chunk(0,0,0,"Classic",blocks)) return 1;
        Region_File::forget_under(dir);
        World_Checkpoint checkpoint;
        if (!checkpoint.open(dir)) return 2;
        World_File world(checkpoint.working()/"world.json");
        if (!extend_region(world.get_region_path("Classic"),size_mib*mib)) return 3;
        std::vector<double> pauses, totals;
        for (int n=0; n<=9; ++n) {
            const auto started=Clock::now();
            if (!capture(checkpoint,world)) return 4;
            const auto paused=elapsed_ms(started);
            if (checkpoint.wait_background()!=true) return 5;
            if (n) {
                pauses.push_back(paused);
                totals.push_back(elapsed_ms(started));
            }
        }
        std::sort(pauses.begin(),pauses.end());
        std::sort(totals.begin(),totals.end());
        std::cout << std::fixed << std::setprecision(3) << size_mib
                  << " MiB; pause median/max " << pauses[4] << '/' << pauses.back()
                  << " ms; full commit median " << totals[4] << " ms\n";
        Region_File::forget_under(checkpoint.working());
        checkpoint.close();
        fs::remove_all(dir);
    }
}
