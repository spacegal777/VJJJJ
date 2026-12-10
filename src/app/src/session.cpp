#include "vjjjj/app/session.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/doc/serialize.hpp"


namespace vjjjj::app {

Session::~Session() {
    stop();
}

void Session::start(doc::Document initial, bool dirty) {
    auto d = std::make_shared<doc::Document>(std::move(initial));
    d->structure_version = 1;
    d->value_version = 1;
    saved_structure_ = d->structure_version;
    saved_value_ = dirty ? 0 : d->value_version;
    current_.store(d, std::memory_order_release);
    publish_status();
    running_.store(true);
    thread_ = std::thread([this] { thread_main(); });
}

void Session::stop() {
    if (!running_.exchange(false)) return;
    wake();
    thread_.join();
    while (auto c = commands_.try_pop()) delete *c;
    while (retired_.try_pop()) {
    }
}

bool Session::submit(doc::CommandPtr cmd) {
    if (!cmd) return false;
    doc::Command* raw = cmd.release();
    if (!commands_.try_push(raw)) {
        delete raw;
        VJ_LOG_WARN("command queue full; command dropped");
        return false;
    }
    wake();
    return true;
}

void Session::retire(doc::DocPtr doc) {
    // If the queue is full the snapshot is simply released here (rare; costs a free on this thread).
    if (doc) retired_.try_push(std::move(doc));
}

void Session::wake() {
    pending_.store(true, std::memory_order_release);
    cv_.notify_one();
}

void Session::thread_main() {
    core::platform::set_thread_name("vjjjj.control");
    while (running_.load(std::memory_order_acquire)) {
        {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(50), [this] { return pending_.load() || !running_.load(); });
            pending_.store(false);
        }
        while (auto c = commands_.try_pop()) {
            std::unique_ptr<doc::Command> cmd(*c);
            handle(*cmd);
        }
        while (retired_.try_pop()) {
            // Dropping the snapshot frees it on this thread.
        }
    }
}

void Session::publish(doc::DocPtr next) {
    current_.store(std::move(next), std::memory_order_release);
}

void Session::publish_status(std::string message) {
    if (!message.empty()) last_message_ = std::move(message);
    auto s = std::make_shared<SessionStatus>();
    s->can_undo = history_.can_undo();
    s->can_redo = history_.can_redo();
    s->undo_label = history_.undo_label();
    s->redo_label = history_.redo_label();
    s->message = last_message_;
    const doc::DocPtr d = latest();
    s->dirty = d && (d->structure_version != saved_structure_ || d->value_version != saved_value_);
    s->commands = applied_;
    status_.store(std::move(s), std::memory_order_release);
}

void Session::handle(doc::Command& cmd) {
    const doc::DocPtr cur = latest();
    doc::DocPtr next;
    std::string message;
    switch (cmd.kind) {
    case doc::Command::Kind::Edit: next = history_.apply(cur, cmd); break;
    case doc::Command::Kind::Undo: next = history_.undo(cur); break;
    case doc::Command::Kind::Redo: next = history_.redo(cur); break;
    case doc::Command::Kind::Replace:
        if (cmd.replacement) {
            next = history_.replace(cur, cmd.replacement, cmd.label);
            history_.clear(); // a new/opened project starts a fresh history
        }
        break;
    case doc::Command::Kind::Load: {
        auto loaded = doc::load_file(cmd.path);
        if (!loaded) {
            message = "Open failed: " + loaded.error();
            break;
        }
        auto d = std::make_shared<doc::Document>(std::move(*loaded));
        d->structure_version = cur->structure_version + 1;
        d->value_version = cur->value_version + 1;
        history_.clear();
        next = d;
        saved_structure_ = d->structure_version;
        saved_value_ = d->value_version;
        message = "Opened " + cmd.path;
        break;
    }
    case doc::Command::Kind::Save: {
        const std::string path = cmd.path.empty() ? cur->file_path : cmd.path;
        if (path.empty()) {
            message = "Save: no file name";
            break;
        }
        // Store media paths relative to the project file where possible (portable sets).
        auto d = std::make_shared<doc::Document>(*cur);
        for (doc::Node& n : d->nodes) {
            for (auto& [key, value] : n.params) {
                if (doc::is_media_path_key(key) && value.is_string && !value.s.empty()) {
                    value.s = doc::make_stored_path(path, doc::resolve_media_path(*cur, value.s));
                }
            }
        }
        for (doc::MediaBin& b : d->bins) {
            for (doc::BinSlot& sl : b.slots) {
                if (!sl.path.empty()) sl.path = doc::make_stored_path(path, doc::resolve_media_path(*cur, sl.path));
            }
        }
        for (std::string& t : d->music.tracks) t = doc::make_stored_path(path, doc::resolve_media_path(*cur, t));
        d->file_path = path;
        if (auto r = doc::save_file(*d, path); !r) {
            message = "Save failed: " + r.error();
            break;
        }
        // Paths may have become relative: bump versions so the renderer re-resolves them.
        ++d->value_version;
        saved_structure_ = d->structure_version;
        saved_value_ = d->value_version;
        next = d;
        message = "Saved " + path;
        break;
    }
    }
    if (next) {
        ++applied_;
        publish(std::move(next));
    }
    if (!message.empty()) VJ_LOG_INFO("{}", message);
    publish_status(std::move(message));
}

} // namespace vjjjj::app
