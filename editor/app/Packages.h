#pragma once

#include <ayana/packaging/PackageSources.h>

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ayana::editor {

// The open project's packages, for the Packages panel (TODO 7.2 c, D-406). Fetching and reading them is done by a thread of its
// own, one thing at a time. It never changes the project: what was fetched waits until the editor puts it in place, as an undo step.
class Packages {
public:
    struct Item {
        assets::Package package; // when it's missing, only the id, the name and the version
        std::optional<packaging::LockedPackage> locked; // nullopt: the project's own work
        packaging::PackageHolds holds;
        bool changed = false; // since it was installed
        bool missing = false;
    };
    struct Info {
        std::vector<Item> items; // by id
        std::vector<std::string> problems; // folders that aren't used, unmet needs, a lock file that can't be read
        bool looked = false;
    };
    struct Fetched {
        packaging::FetchedPackage what;
        packaging::PackageHolds holds;
        std::vector<std::string> problems; // what would be missing with it
        bool restored = false;             // it's what was there: nothing to ask
    };

    Packages();
    ~Packages();
    Packages(const Packages&) = delete;
    Packages& operator=(const Packages&) = delete;

    void open(const std::filesystem::path& project); // empty: none
    void refresh();
    std::shared_ptr<const Info> info() const;

    void fetch(std::string source); // as parsePackageSource reads it
    void update(std::string id, std::string revision = {});
    void restore();                 // each that's missing
    void findVersions(std::string id);
    std::optional<std::vector<std::string>> versions(const std::string& id) const; // nullopt: not known yet
    std::optional<Fetched> take(); // the next that was fetched

    std::string running() const; // "Getting https://...", or empty
    std::string error() const;
    void clearError();

private:
    void add(std::string what, std::function<std::string(const std::filesystem::path&)> run); // `run` gives an error, or ""
    std::string keep(const std::filesystem::path& project, const packaging::PackageSource& source, const std::string& id, const packaging::LockedPackage* exactly);
    static Info look(const std::filesystem::path& project);
    packaging::PackageOptions options(const std::filesystem::path& project);

    struct Work {
        std::string what;
        std::function<std::string(const std::filesystem::path&)> run;
    };
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::filesystem::path m_project;
    std::shared_ptr<const Info> m_info = std::make_shared<Info>();
    std::deque<Work> m_work;
    std::deque<Fetched> m_fetched;
    std::map<std::string, std::vector<std::string>> m_versions;
    std::string m_running, m_error;
    bool m_again = false;
    std::jthread m_thread;
};

} // namespace ayana::editor
