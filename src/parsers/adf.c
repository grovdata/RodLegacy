// ADFlib's headers warn in our translation unit; not our code.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wimplicit-int-conversion"
#endif
#include "adflib.h"
#include "adf_dev_type.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif
#include "parsers/adf.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#else
#define strcasecmp _stricmp
#endif

struct AdfDevice* adf_mount_device(const char* filename, int readonly) {
    return adfDevOpen(filename, readonly ? ADF_ACCESS_MODE_READONLY : ADF_ACCESS_MODE_READWRITE);
}

void adf_unmount_device(struct AdfDevice* dev) {
    adfDevClose(dev);
}

struct AdfVolume* adf_mount_volume(struct AdfDevice* dev, int vol_num, int readonly) {
    return adfVolMount(dev, vol_num, readonly ? ADF_ACCESS_MODE_READONLY : ADF_ACCESS_MODE_READWRITE);
}

void adf_unmount_volume(struct AdfVolume* vol) {
    adfVolUnMount(vol);
}

// Read-only ADF image held in a memory buffer (no temp file / no /tmp).
struct MemAdfData {
    const unsigned char* data;
    size_t size;
};

static ADF_RETCODE memAdfClose(struct AdfDevice* const dev) {
    free(dev->drvData);
    free(dev->name);
    free(dev);
    return ADF_RC_OK;
}

static ADF_RETCODE memAdfRead(const struct AdfDevice* const dev,
                              const uint32_t block,
                              const uint32_t lenBlocks,
                              uint8_t* const buf) {
    const struct MemAdfData* d = (const struct MemAdfData*)dev->drvData;
    const size_t off = (size_t)block * (size_t)dev->geometry.blockSize;
    const size_t n = (size_t)lenBlocks * (size_t)dev->geometry.blockSize;
    if (block + lenBlocks > dev->sizeBlocks || off + n > d->size) return ADF_RC_ERROR;
    memcpy(buf, d->data + off, n);
    return ADF_RC_OK;
}

static ADF_RETCODE memAdfWrite(const struct AdfDevice* const dev,
                               const uint32_t block,
                               const uint32_t lenBlocks,
                               const uint8_t* const buf) {
    (void)dev;
    (void)block;
    (void)lenBlocks;
    (void)buf;
    return ADF_RC_ERROR;
}

static bool memAdfIsNative(void) { return false; }

static const struct AdfDeviceDriver memAdfDriver = {
    .name = "memadf",
    .data = NULL,
    .createDev = NULL,
    .openDev = NULL,
    .closeDev = memAdfClose,
    .readSectors = memAdfRead,
    .writeSectors = memAdfWrite,
    .isNative = memAdfIsNative,
    .isDevice = NULL,
};

static struct AdfDevice* adf_open_memory(const unsigned char* data, size_t size) {
    if (!data || size == 0 || (size % ADF_DEV_BLOCK_SIZE) != 0) return NULL;

    struct AdfDevice* dev = (struct AdfDevice*)malloc(sizeof(struct AdfDevice));
    if (!dev) return NULL;
    struct MemAdfData* mem = (struct MemAdfData*)malloc(sizeof(struct MemAdfData));
    if (!mem) {
        free(dev);
        return NULL;
    }
    mem->data = data;
    mem->size = size;

    memset(dev, 0, sizeof(*dev));
    dev->drvData = mem;
    dev->readOnly = true;
    dev->geometry.blockSize = ADF_DEV_BLOCK_SIZE;
    dev->sizeBlocks = (uint32_t)(size / ADF_DEV_BLOCK_SIZE);
    // Match adfDevOpenWithDrv_: class/type from size, then floppy geometry.
    // Without cylinders/heads/sectors, adfMountFlop sets lastBlock to -1.
    dev->class = adfDevGetClassBySizeBlocks(dev->sizeBlocks);
    dev->type = adfDevGetTypeBySizeBlocks(dev->sizeBlocks);
    if (dev->type != ADF_DEVTYPE_UNKNOWN) {
        dev->geometry = adfDevTypeGetGeometry(dev->type);
    } else if (dev->class == ADF_DEVCLASS_HARDDISK ||
               dev->class == ADF_DEVCLASS_HARDFILE) {
        dev->geometry.cylinders = dev->sizeBlocks;
        dev->geometry.heads = 1;
        dev->geometry.sectors = 1;
        dev->geometry.blockSize = ADF_DEV_BLOCK_SIZE;
    } else {
        free(mem);
        free(dev);
        return NULL;
    }
    dev->rdb.status = ADF_DEV_RDB_STATUS_NOTFOUND;
    dev->rdb.block = NULL;
    dev->nVol = 0;
    dev->volList = NULL;
    dev->mounted = false;
    dev->drv = &memAdfDriver;
    dev->name = strdup("memadf");
    if (!dev->name) {
        free(mem);
        free(dev);
        return NULL;
    }
    return dev;
}

static int adf_lib_ready(void) {
    if (adfLibInit() != ADF_RC_OK) {
        fprintf(stderr, "adfLibInit failed (endian/layout check)\n");
        return 0;
    }
    adfEnvSetProperty(ADF_PR_QUIET, true);
    return 1;
}

static AdfFileData* read_file_from_vol(struct AdfVolume* vol, const char* file_to_extract) {
    struct AdfFile* file = adfFileOpen(vol, file_to_extract, ADF_FILE_MODE_READ);
    if (!file) return NULL;

    const size_t total_size = file->fileHdr->byteSize;
    unsigned char* buffer = (unsigned char*)malloc(total_size);
    if (!buffer) {
        adfFileClose(file);
        return NULL;
    }

    size_t current_pos = 0;
    while (!adfFileAtEOF(file)) {
        unsigned n = adfFileRead(file, total_size - current_pos, buffer + current_pos);
        if (n == 0) break;
        current_pos += n;
    }
    adfFileClose(file);

    if (current_pos != total_size) {
        free(buffer);
        return NULL;
    }

    AdfFileData* result = (AdfFileData*)malloc(sizeof(AdfFileData));
    if (!result) {
        free(buffer);
        return NULL;
    }
    result->data = buffer;
    result->size = total_size;
    return result;
}

static void close_mounted(struct AdfVolume* vol, struct AdfDevice* dev) {
    if (vol) adfVolUnMount(vol);
    if (dev) {
        adfDevUnMount(dev);
        adfDevClose(dev);
    }
    adfLibCleanUp();
}

struct AdfFileData* extract_adf_file_to_memory(const char *adf_path, const char *file_to_extract) {
    struct AdfDevice *dev = NULL;
    struct AdfVolume *vol = NULL;
    AdfFileData* result = NULL;

    if (!adf_lib_ready()) return NULL;

    dev = adfDevOpen(adf_path, ADF_ACCESS_MODE_READONLY);
    if (!dev) {
        fprintf(stderr, "Cannot open ADF file: %s\n", adf_path);
        goto cleanup;
    }
    if (adfDevMount(dev) != ADF_RC_OK) {
        fprintf(stderr, "Cannot mount ADF device: %s\n", adf_path);
        goto cleanup;
    }
    vol = adfVolMount(dev, 0, ADF_ACCESS_MODE_READONLY);
    if (!vol) {
        fprintf(stderr, "Cannot mount volume from ADF: %s\n", adf_path);
        goto cleanup;
    }

    result = read_file_from_vol(vol, file_to_extract);
    if (!result) {
        fprintf(stderr, "Cannot find file '%s' in ADF\n", file_to_extract);
    }

cleanup:
    close_mounted(vol, dev);
    return result;
}

int extract_adf_files_from_buffer(const unsigned char *adf_data, size_t adf_size,
                                  const char *const *names, AdfFileData **out, size_t count) {
    struct AdfDevice *dev = NULL;
    struct AdfVolume *vol = NULL;

    if (!names || !out) return 0;
    for (size_t i = 0; i < count; ++i) out[i] = NULL;

    if (!adf_lib_ready()) return 0;

    dev = adf_open_memory(adf_data, adf_size);
    if (!dev) {
        fprintf(stderr, "extract_adf_files_from_buffer: cannot open memory ADF (%zu bytes)\n", adf_size);
        adfLibCleanUp();
        return 0;
    }
    if (adfDevMount(dev) != ADF_RC_OK) {
        fprintf(stderr, "extract_adf_files_from_buffer: cannot mount memory ADF\n");
        adfDevClose(dev);
        adfLibCleanUp();
        return 0;
    }
    vol = adfVolMount(dev, 0, ADF_ACCESS_MODE_READONLY);
    if (!vol) {
        fprintf(stderr, "extract_adf_files_from_buffer: cannot mount volume\n");
        adfDevUnMount(dev);
        adfDevClose(dev);
        adfLibCleanUp();
        return 0;
    }

    for (size_t i = 0; i < count; ++i) {
        if (!names[i]) continue;
        out[i] = read_file_from_vol(vol, names[i]);
    }

    close_mounted(vol, dev);
    return 1;
}

struct AdfFileData* extract_adf_file_from_buffer(const unsigned char *adf_data, size_t adf_size,
                                                  const char *file_to_extract) {
    AdfFileData* out = NULL;
    if (!extract_adf_files_from_buffer(adf_data, adf_size, &file_to_extract, &out, 1)) {
        return NULL;
    }
    if (!out) {
        fprintf(stderr, "Cannot find file '%s' in ADF\n", file_to_extract);
    }
    return out;
}

static int has_suffix_ci(const char *name, const char *suffix) {
    if (!suffix || !*suffix) return 1;
    size_t nameLen = strlen(name);
    size_t sufLen = strlen(suffix);
    if (sufLen > nameLen) return 0;
    return strcasecmp(name + (nameLen - sufLen), suffix) == 0;
}

static AdfFileNameList* list_from_vol(struct AdfVolume* vol, const char* suffix) {
    if (adfToRootDir(vol) != ADF_RC_OK) return NULL;

    size_t capacity = 16;
    size_t count = 0;
    char** names = (char**)malloc(capacity * sizeof(char*));
    if (!names) return NULL;

    struct AdfList* entryList = adfGetDirEnt(vol, vol->curDirPtr);
    for (struct AdfList* cell = entryList; cell != NULL; cell = cell->next) {
        struct AdfEntry* entry = (struct AdfEntry*)cell->content;
        if (!entry || entry->type != ADF_ST_FILE) continue;
        if (!has_suffix_ci(entry->name, suffix)) continue;
        if (count == capacity) {
            capacity *= 2;
            char** grown = (char**)realloc(names, capacity * sizeof(char*));
            if (!grown) {
                for (size_t i = 0; i < count; ++i) free(names[i]);
                free(names);
                adfFreeDirList(entryList);
                return NULL;
            }
            names = grown;
        }
        names[count] = strdup(entry->name);
        if (!names[count]) {
            for (size_t i = 0; i < count; ++i) free(names[i]);
            free(names);
            adfFreeDirList(entryList);
            return NULL;
        }
        ++count;
    }
    adfFreeDirList(entryList);

    AdfFileNameList* result = (AdfFileNameList*)malloc(sizeof(AdfFileNameList));
    if (!result) {
        for (size_t i = 0; i < count; ++i) free(names[i]);
        free(names);
        return NULL;
    }
    result->names = names;
    result->count = count;
    return result;
}

struct AdfFileNameList* list_adf_files_to_memory(const char *adf_path, const char *suffix) {
    struct AdfDevice *dev = NULL;
    struct AdfVolume *vol = NULL;
    AdfFileNameList* result = NULL;

    if (!adf_lib_ready()) return NULL;

    dev = adfDevOpen(adf_path, ADF_ACCESS_MODE_READONLY);
    if (!dev) {
        fprintf(stderr, "Cannot open ADF file: %s\n", adf_path);
        goto cleanup;
    }
    if (adfDevMount(dev) != ADF_RC_OK) {
        fprintf(stderr, "Cannot mount ADF device: %s\n", adf_path);
        goto cleanup;
    }
    vol = adfVolMount(dev, 0, ADF_ACCESS_MODE_READONLY);
    if (!vol) {
        fprintf(stderr, "Cannot mount volume from ADF: %s\n", adf_path);
        goto cleanup;
    }

    result = list_from_vol(vol, suffix);
    if (!result) {
        fprintf(stderr, "Cannot read root directory of ADF: %s\n", adf_path);
    }

cleanup:
    close_mounted(vol, dev);
    return result;
}

struct AdfFileNameList* list_adf_files_from_buffer(const unsigned char *adf_data, size_t adf_size,
                                                    const char *suffix) {
    struct AdfDevice *dev = NULL;
    struct AdfVolume *vol = NULL;
    AdfFileNameList* result = NULL;

    if (!adf_lib_ready()) return NULL;

    dev = adf_open_memory(adf_data, adf_size);
    if (!dev) {
        fprintf(stderr, "list_adf_files_from_buffer: cannot open memory ADF (%zu bytes)\n", adf_size);
        adfLibCleanUp();
        return NULL;
    }
    if (adfDevMount(dev) != ADF_RC_OK) {
        fprintf(stderr, "list_adf_files_from_buffer: cannot mount memory ADF\n");
        adfDevClose(dev);
        adfLibCleanUp();
        return NULL;
    }
    vol = adfVolMount(dev, 0, ADF_ACCESS_MODE_READONLY);
    if (!vol) {
        fprintf(stderr, "list_adf_files_from_buffer: cannot mount volume\n");
        adfDevUnMount(dev);
        adfDevClose(dev);
        adfLibCleanUp();
        return NULL;
    }

    result = list_from_vol(vol, suffix);
    if (!result) {
        fprintf(stderr, "list_adf_files_from_buffer: cannot read root directory\n");
    }

    close_mounted(vol, dev);
    return result;
}

void free_adf_file_name_list(struct AdfFileNameList* list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; ++i) free(list->names[i]);
    free(list->names);
    free(list);
}

void free_adf_file_data(AdfFileData* data) {
    if (data) {
        free(data->data);
        free(data);
    }
}
