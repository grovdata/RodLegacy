#include "core/zip_utils.h"
#include "core/log.h"

// miniz's unused static zlib shims warn; not our code.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
extern "C" {
    #include "miniz.h"
}
#ifdef __clang__
#pragma clang diagnostic pop
#endif

static std::vector<uint8_t> ExtractOne(mz_zip_archive& zip, const std::string& entryName) {
    int idx = mz_zip_reader_locate_file(&zip, entryName.c_str(), nullptr, 0);
    if (idx < 0) {
        LOG_WARN("ZipExtract: '%s' not found", entryName.c_str());
        return {};
    }

    mz_zip_archive_file_stat stat = {};
    if (!mz_zip_reader_file_stat(&zip, idx, &stat)) {
        LOG_WARN("ZipExtract: stat failed for '%s'", entryName.c_str());
        return {};
    }

    std::vector<uint8_t> buf(stat.m_uncomp_size);
    if (!mz_zip_reader_extract_to_mem(&zip, idx, buf.data(), buf.size(), 0)) {
        LOG_WARN("ZipExtract: extraction failed for '%s'", entryName.c_str());
        return {};
    }
    return buf;
}

std::vector<uint8_t> ZipExtractToMemory(const fs::path& zipPath, const std::string& entryName) {
    mz_zip_archive zip = {};
    if (!mz_zip_reader_init_file(&zip, zipPath.string().c_str(), 0)) {
        LOG_WARN("ZipExtractToMemory: cannot open zip: %s", zipPath.string().c_str());
        return {};
    }
    std::vector<uint8_t> buf = ExtractOne(zip, entryName);
    mz_zip_reader_end(&zip);
    return buf;
}

std::vector<std::vector<uint8_t>> ZipExtractMany(const fs::path& zipPath,
                                                 const std::vector<std::string>& entryNames) {
    std::vector<std::vector<uint8_t>> out(entryNames.size());
    mz_zip_archive zip = {};
    if (!mz_zip_reader_init_file(&zip, zipPath.string().c_str(), 0)) {
        LOG_WARN("ZipExtractMany: cannot open zip: %s", zipPath.string().c_str());
        return out;
    }
    for (size_t i = 0; i < entryNames.size(); ++i) {
        out[i] = ExtractOne(zip, entryNames[i]);
    }
    mz_zip_reader_end(&zip);
    return out;
}

bool ZipContainsFile(const fs::path& zipPath, const std::string& entryName) {
    return ZipContainsAll(zipPath, {entryName});
}

bool ZipContainsAll(const fs::path& zipPath, const std::vector<std::string>& entryNames) {
    mz_zip_archive zip = {};
    if (!mz_zip_reader_init_file(&zip, zipPath.string().c_str(), 0)) {
        return false;
    }
    bool ok = true;
    for (const std::string& name : entryNames) {
        if (mz_zip_reader_locate_file(&zip, name.c_str(), nullptr, 0) < 0) {
            ok = false;
            break;
        }
    }
    mz_zip_reader_end(&zip);
    return ok;
}
