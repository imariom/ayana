#include "Packages.h"

#include <algorithm>
#include <utility>

namespace ayana::editor {

namespace fs = std::filesystem;

Packages::Packages() {
    m_thread = std::jthread([this](std::stop_token stop) {
        while (!stop.stop_requested()) {
            Work work;
            fs::path project;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, stop, [this] { return m_again || !m_work.empty(); });
                if (stop.stop_requested()) return;
                project = m_project;
                if (!m_work.empty()) {
                    work = std::move(m_work.front());
                    m_work.pop_front();
                    m_running = work.what;
                    m_error.clear();
                } else {
                    m_again = false;
                }
            }
            std::string error = work.run ? work.run(project) : std::string();
            Info info = work.run ? Info{} : look(project);
            std::scoped_lock lock(m_mutex);
            m_running.clear();
            if (project != m_project) continue; // another one was opened meanwhile
            if (work.run) m_error = std::move(error);
            else m_info = std::make_shared<Info>(std::move(info));
        }
    });
}

Packages::~Packages() {
    m_thread.request_stop();
    m_wake.notify_all();
}

void Packages::open(const fs::path& project) {
    std::scoped_lock lock(m_mutex);
    if (project == m_project) return;
    m_project = project;
    m_info = std::make_shared<Info>();
    m_work.clear();
    m_fetched.clear();
    m_versions.clear();
    m_error.clear();
    m_again = true;
    m_wake.notify_all();
}

void Packages::refresh() {
    std::scoped_lock lock(m_mutex);
    m_again = true;
    m_wake.notify_all();
}

std::shared_ptr<const Packages::Info> Packages::info() const {
    std::scoped_lock lock(m_mutex);
    return m_info;
}

Packages::Info Packages::look(const fs::path& project) {
    Info info;
    info.looked = true;
    if (project.empty()) return info;
    std::string error;
    const auto lock = packaging::readPackageLock(project, error);
    if (!lock) info.problems.push_back(error);
    for (assets::Package& p : assets::installedPackages(project / "Packages", &info.problems)) {
        Item item;
        if (lock)
            if (const auto it = lock->find(p.id); it != lock->end()) {
                item.locked = it->second;
                item.changed = packaging::packageChanged(project, p.id, it->second);
            }
        item.holds = packaging::packageHolds(p.root);
        item.package = std::move(p);
        info.items.push_back(std::move(item));
    }
    std::vector<assets::Package> here;
    for (const Item& i : info.items) here.push_back(i.package);
    for (std::string& p : assets::unmetNeeds(here, versionString())) info.problems.push_back(std::move(p));
    if (lock)
        for (const std::string& id : packaging::missingPackages(project, *lock)) {
            Item item;
            item.package.id = item.package.name = id;
            item.package.version = lock->at(id).version;
            item.locked = lock->at(id);
            item.missing = true;
            info.items.push_back(std::move(item));
        }
    std::ranges::sort(info.items, {}, [](const Item& i) { return i.package.id; });
    return info;
}

void Packages::add(std::string what, std::function<std::string(const fs::path&)> run) {
    std::scoped_lock lock(m_mutex);
    if (m_project.empty()) return;
    m_work.push_back({std::move(what), std::move(run)});
    m_wake.notify_all();
}

packaging::PackageOptions Packages::options(const fs::path& project) {
    return {project, false, [this](const std::string& step) {
                std::scoped_lock lock(m_mutex);
                m_running = step;
            }};
}

std::string Packages::keep(const fs::path& project, const packaging::PackageSource& source, const std::string& id, const packaging::LockedPackage* exactly) {
    std::string error;
    auto what = packaging::fetchPackage(options(project), source, id, exactly, error);
    if (!what) return error;
    Fetched f;
    f.holds = packaging::packageHolds(what->files);
    f.restored = exactly != nullptr;
    std::vector<assets::Package> then = assets::installedPackages(project / "Packages");
    std::erase_if(then, [&](const assets::Package& p) { return p.id == what->package.id; });
    then.push_back(what->package);
    f.problems = assets::unmetNeeds(then, versionString());
    f.what = std::move(*what);
    std::scoped_lock lock(m_mutex);
    if (project == m_project) m_fetched.push_back(std::move(f));
    return {};
}

void Packages::fetch(std::string source) {
    add("Getting " + source, [this, source](const fs::path& project) {
        std::string error;
        const auto parsed = packaging::parsePackageSource(source, project, error);
        return parsed ? keep(project, *parsed, {}, nullptr) : error;
    });
}

void Packages::update(std::string id, std::string revision) {
    add("Getting " + id, [this, id, revision](const fs::path& project) {
        std::string error;
        const auto lock = packaging::readPackageLock(project, error);
        if (!lock) return error;
        const auto source = packaging::lockedSource(options(project), *lock, id, revision, error);
        return source ? keep(project, *source, id, nullptr) : error;
    });
}

void Packages::restore() {
    add("Getting what's missing", [this](const fs::path& project) {
        std::string error, errors;
        const auto lock = packaging::readPackageLock(project, error);
        if (!lock) return error;
        for (const std::string& id : packaging::missingPackages(project, *lock)) {
            const auto source = packaging::lockedSource(options(project), *lock, id, {}, error);
            if (std::string why = source ? keep(project, *source, id, &lock->at(id)) : error; !why.empty()) errors += (errors.empty() ? "" : "\n") + why;
        }
        return errors;
    });
}

void Packages::findVersions(std::string id) {
    add("Looking for versions of " + id, [this, id](const fs::path& project) {
        std::string error;
        const auto lock = packaging::readPackageLock(project, error);
        if (!lock) return error;
        const auto source = packaging::lockedSource(options(project), *lock, id, {}, error);
        if (!source) return error;
        auto found = packaging::packageVersions(*source, error);
        std::scoped_lock guard(m_mutex);
        if (project == m_project) m_versions[id] = std::move(found);
        return error;
    });
}

std::optional<std::vector<std::string>> Packages::versions(const std::string& id) const {
    std::scoped_lock lock(m_mutex);
    const auto it = m_versions.find(id);
    return it == m_versions.end() ? std::nullopt : std::optional(it->second);
}

std::optional<Packages::Fetched> Packages::take() {
    std::scoped_lock lock(m_mutex);
    if (m_fetched.empty()) return std::nullopt;
    std::optional<Fetched> f = std::move(m_fetched.front());
    m_fetched.pop_front();
    return f;
}

std::string Packages::running() const {
    std::scoped_lock lock(m_mutex);
    return !m_running.empty() ? m_running : m_work.empty() ? std::string() : m_work.front().what;
}

std::string Packages::error() const {
    std::scoped_lock lock(m_mutex);
    return m_error;
}

void Packages::clearError() {
    std::scoped_lock lock(m_mutex);
    m_error.clear();
}

} // namespace ayana::editor
