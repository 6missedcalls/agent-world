#pragma once

#include <memory>
#include <string>

namespace agent_world {

// Owned and polled by the window thread. Each press gets a fresh recognition session.
class VoiceInput {
public:
    enum class Phase { idle, authorizing, listening, finishing, complete };

    void start();
    void stop();
    void cancel();
    void update(bool focused);
    Phase phase() const;
    const std::string& transcript() const;
    const std::string& notice() const;
    int seconds() const;

#ifndef AGENT_WORLD_PORTABLE
    enum class Permission { none, speech, microphone };
    // The composer releases a completed session before drawing its notice.
    Permission denied() const { return denied_; }
    bool open_settings() const;
#endif

private:
#ifndef AGENT_WORLD_PORTABLE
    Permission denied_ = Permission::none;
#endif
    struct Session;
    std::shared_ptr<Session> session_;
};

}  // namespace agent_world
