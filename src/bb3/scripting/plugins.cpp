/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include <eez/core/util.h>

#include <bb3/debug_log.h>
#include <bb3/scripting/plugins.h>

#if !defined(__EMSCRIPTEN__)
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif
#endif

namespace eez {
namespace scripting {

#if defined(__EMSCRIPTEN__)

// the web simulator can't load dynamic libraries

const bb3_script_plugin_t *findPlugin(const char *filePath) {
    return nullptr;
}

bool hasPluginForFileType(FileType fileType) {
    return false;
}

#else

#ifdef _WIN32
static const char FOLDER_SEPARATOR = ';';
static const char LIBRARY_EXTENSION[] = ".dll";
#else
static const char FOLDER_SEPARATOR = ':';
#ifdef __APPLE__
static const char LIBRARY_EXTENSION[] = ".dylib";
#else
static const char LIBRARY_EXTENSION[] = ".so";
#endif
#endif

// the library file names: script-<language>.dll (.so, .dylib)
static const char LIBRARY_FILE_PREFIX[] = "script-";
static const size_t LIBRARY_FILE_PREFIX_LENGTH = sizeof(LIBRARY_FILE_PREFIX) - 1;

struct Plugin {
    const bb3_script_plugin_t *plugin;
    std::string path;
};

static std::once_flag g_loadOnce;
static std::vector<Plugin> g_plugins;

static std::filesystem::path getExecutableFolder() {
#ifdef _WIN32
    char path[MAX_PATH];
    DWORD length = GetModuleFileNameA(NULL, path, sizeof(path));
    if (length == 0 || length == sizeof(path)) {
        return {};
    }
#elif defined(__APPLE__)
    char path[4096];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) {
        return {};
    }
#else
    char path[4096];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length < 0) {
        return {};
    }
    path[length] = 0;
#endif
    return std::filesystem::path(path).parent_path();
}

// the folders with the plugins: EEZ_BB3_SCRIPT_PLUGIN_PATH (separated like
// PATH) or the folder of the executable and, on the CM5, the folder of the
// installed plugins
static std::vector<std::filesystem::path> getPluginFolders() {
    std::vector<std::filesystem::path> folders;

    const char *pathVariable = getenv("EEZ_BB3_SCRIPT_PLUGIN_PATH");
    if (pathVariable) {
        std::string text = pathVariable;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find(FOLDER_SEPARATOR, start);
            if (end == std::string::npos) {
                end = text.size();
            }
            if (end > start) {
                folders.push_back(text.substr(start, end - start));
            }
            start = end + 1;
        }
        return folders;
    }

    std::filesystem::path executableFolder = getExecutableFolder();
    if (!executableFolder.empty()) {
        folders.push_back(executableFolder);
    }
#if defined(EEZ_PLATFORM_CM5_RASPI)
    folders.push_back("/usr/lib/bb3-plus/scripting");
#endif
    return folders;
}

static void *openLibrary(const std::string &path) {
#ifdef _WIN32
    return LoadLibraryA(path.c_str());
#else
    return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

static void closeLibrary(void *library) {
#ifdef _WIN32
    FreeLibrary((HMODULE)library);
#else
    dlclose(library);
#endif
}

static void *getLibrarySymbol(void *library, const char *name) {
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)library, name);
#else
    return dlsym(library, name);
#endif
}

static const Plugin *findPluginOfExtension(const char *extension) {
    for (const Plugin &plugin : g_plugins) {
        for (const char *const *pluginExtension = plugin.plugin->extensions; *pluginExtension; pluginExtension++) {
            if (strcicmp(*pluginExtension, extension) == 0) {
                return &plugin;
            }
        }
    }
    return nullptr;
}

// the reason the plugin can't be used, nullptr if it can
static const char *checkPlugin(const bb3_script_plugin_t *plugin) {
    if (!plugin) {
        return "no plugin description";
    }
    if (plugin->interface_version != BB3_SCRIPT_PLUGIN_INTERFACE_VERSION) {
        return "built for another interface version";
    }
    if (!plugin->language || !plugin->run || !plugin->extensions || !plugin->extensions[0]) {
        return "incomplete plugin description";
    }
    for (const char *const *extension = plugin->extensions; *extension; extension++) {
        if (findPluginOfExtension(*extension)) {
            return "a loaded plugin has the same file extension";
        }
    }
    return nullptr;
}

static void loadPlugin(const std::filesystem::path &file) {
    std::string path = file.string();

    void *library = openLibrary(path);
    if (!library) {
        debug_log::report("error", "script", -1, "Script plugin %s: can't be loaded", path.c_str());
        return;
    }

    auto getPlugin = (bb3_script_plugin_get_func_t)getLibrarySymbol(library, BB3_SCRIPT_PLUGIN_GET_FUNC_NAME);
    if (!getPlugin) {
        debug_log::report("error", "script", -1, "Script plugin %s: no function %s", path.c_str(), BB3_SCRIPT_PLUGIN_GET_FUNC_NAME);
        closeLibrary(library);
        return;
    }

    const bb3_script_plugin_t *plugin = getPlugin();
    const char *problem = checkPlugin(plugin);
    if (problem) {
        debug_log::report("error", "script", -1, "Script plugin %s: %s", path.c_str(), problem);
        closeLibrary(library);
        return;
    }

    // the library stays loaded until BB3+ ends
    g_plugins.push_back({ plugin, path });
    DebugLogInfo(debug_log::LEVEL_BASIC, "script", "Script plugin %s: %s", plugin->language, path.c_str());
}

static void loadPluginsOfFolder(const std::filesystem::path &folder) {
    std::vector<std::filesystem::path> files;
    try {
        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator(folder, ec)) {
            std::string name = entry.path().filename().string();
            if (name.size() > LIBRARY_FILE_PREFIX_LENGTH &&
                name.compare(0, LIBRARY_FILE_PREFIX_LENGTH, LIBRARY_FILE_PREFIX) == 0 &&
                endsWithNoCase(name.c_str(), LIBRARY_EXTENSION) &&
                entry.is_regular_file(ec)) {
                files.push_back(entry.path());
            }
        }
    } catch (const std::filesystem::filesystem_error &) {
        // a folder that can't be read has no plugins
    }

    // the same order at every start: of two plugins with the same extension
    // always the same one is used
    std::sort(files.begin(), files.end());
    for (const auto &file : files) {
        loadPlugin(file);
    }
}

static void loadPlugins() {
    for (const auto &folder : getPluginFolders()) {
        loadPluginsOfFolder(folder);
    }
}

const bb3_script_plugin_t *findPlugin(const char *filePath) {
    const char *name = filePath;
    for (const char *p = filePath; *p; p++) {
        if (*p == '/' || *p == '\\') {
            name = p + 1;
        }
    }

    const char *extension = strrchr(name, '.');
    if (!extension) {
        return nullptr;
    }

    std::call_once(g_loadOnce, loadPlugins);
    const Plugin *plugin = findPluginOfExtension(extension);
    return plugin ? plugin->plugin : nullptr;
}

bool hasPluginForFileType(FileType fileType) {
    const char *extension = getExtensionFromFileType(fileType);
    if (!extension) {
        return false;
    }

    std::call_once(g_loadOnce, loadPlugins);
    return findPluginOfExtension(extension) != nullptr;
}

#endif

} // scripting
} // eez
