#pragma once

// Where a project's packages come from (TODO 7.2 b, D-405): a folder, a .zip or a Git address. What was installed is in the
// project's Packages/packages.lock, a file to read, compare and commit:
//
//   ayana-packages 1
//
//   [studio.talk]
//   version = 1.2.0
//   from = https://example.com/studio/talk.git#v1.2.0
//   commit = 5c1f0e...              Git: exactly this one
//   contents = 0f3a...              what its files add up to
//
// A folder in Packages that the lock file doesn't name is the project's own work, and is never replaced.

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <ayana/assets/Package.h>
#include <ayana/core/Types.h>

namespace ayana::packaging {

inline constexpr std::string_view kLockFile = "packages.lock";

struct PackageSource {
    enum class Kind { Folder, Zip, Git };
    Kind kind = Kind::Folder;
    std::string where;    // the path or the address
    std::string revision; // Git: a tag, a branch or a commit; empty: what the address has as its default
    std::string folder;   // Git: the package's folder in there; empty: found

    // As it's written: "../shared/talk", "talk.zip", "https://host/talk.git#v1.2.0", "...#v1.2.0:packages/talk", "...#:packages/talk".
    std::string text() const;
};
// Whether there's something at it isn't looked at, except to tell a folder from a .zip. nullopt, with `error` set, when it can't be one.
std::optional<PackageSource> parsePackageSource(std::string_view text, const std::filesystem::path& relativeTo, std::string& error);

struct LockedPackage {
    std::string version;
    std::string from; // PackageSource::text(); paths are relative to the project's folder when they can be
    std::string commit;
    std::string contents;
    bool operator==(const LockedPackage&) const = default;
};
using PackageLock = std::map<std::string, LockedPackage>; // by id

// No file: an empty lock. nullopt, with `error` set, when it can't be read.
std::optional<PackageLock> readPackageLock(const std::filesystem::path& project, std::string& error);
std::string packageLockText(const PackageLock& lock); // what's in the file
bool writePackageLock(const std::filesystem::path& project, const PackageLock& lock, std::string& error);

// What a package's files add up to, without .meta files (the editor writes those) and hidden ones. Empty when it can't be read.
std::string packageContents(const std::filesystem::path& folder);
// It's in the lock file, and its files aren't the ones that were installed.
bool packageChanged(const std::filesystem::path& project, const std::string& id, const LockedPackage& locked);
// In the lock file, but not in the project.
std::vector<std::string> missingPackages(const std::filesystem::path& project, const PackageLock& lock);

// What's in a package, by kind: {"Scenes", 2}, {"C# scripts", 4}. In the order of a list to show.
struct PackageHolds {
    std::vector<std::pair<std::string, usize>> kinds;
    usize files = 0;
    u64 bytes = 0;
    // C#, C++ and programs aren't kept from anything on this computer; Lua is, by its sandbox.
    bool unlimitedCode = false;
    bool extendsEditor = false; // it adds to the editor (D-407), in Lua too
};
PackageHolds packageHolds(const std::filesystem::path& folder);

struct PackageResult {
    bool ok = false;
    std::string error;
    assets::Package package;            // what's installed now
    std::string before;                 // the version that was there; empty: none
    std::vector<std::string> problems;  // what packages now miss: a sentence each. It's installed all the same
};
struct PackageOptions {
    std::filesystem::path project;
    bool force = false; // replace a package that was changed, or that's the project's own
    std::function<void(const std::string& step)> progress;
};

// A package that's here and checked, but not in the project yet: `files` is ready to be renamed to Packages/<id>.
struct FetchedPackage {
    assets::Package package;
    LockedPackage entry;        // for the lock file
    std::filesystem::path files;
    std::string before;         // the version that would be replaced; empty: none
    std::string loses;          // why replacing it would lose work; empty: it wouldn't
    std::shared_ptr<void> place; // the temporary folder `files` is in: it goes with this
};
// `id`: the package it has to be; `exactly`: the files too (restoring). nullopt, with `error` set, when there's none to use.
std::optional<FetchedPackage> fetchPackage(const PackageOptions& options, const PackageSource& source, const std::string& id, const LockedPackage* exactly, std::string& error);
// The source of one that's in the lock file, at another `revision` if one is given.
std::optional<PackageSource> lockedSource(const PackageOptions& options, const PackageLock& lock, const std::string& id, const std::string& revision, std::string& error);
// The tags of a Git address that are versions ("v1.2.0", "1.2"), the newest first.
std::vector<std::string> packageVersions(const PackageSource& source, std::string& error);

// Each takes as long as the source does: seconds, for a Git address. Nothing in Packages changes unless all of it worked.
PackageResult installPackage(const PackageOptions& options, const PackageSource& source);
// From where it came. `revision`: another one than before (Git only); empty: the same, which may have moved on.
PackageResult updatePackage(const PackageOptions& options, const std::string& id, const std::string& revision = {});
// The ones that are missing, exactly as they were: another commit or other files are an error.
std::vector<PackageResult> restorePackages(const PackageOptions& options);
// Its folder and its lines in the lock file. `discard` puts the folder in the Trash or deletes it; empty: deleted.
bool removePackage(const PackageOptions& options, const std::string& id, std::string& error,
                   const std::function<bool(const std::filesystem::path&)>& discard = {});

// Unpacks a .zip into an empty folder. Its names and sizes are checked first: nothing is written outside of `to`.
bool readZip(const std::filesystem::path& zip, const std::filesystem::path& to, std::string& error);

} // namespace ayana::packaging
