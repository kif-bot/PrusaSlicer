#include "Slic3r/Biz/AppInstance/AbstractAppInstanceMessageHandler.hpp"

#include <Slic3r/Biz/Platform/PlatformServices.hpp>
#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/Biz/Platform/ISingleInstanceChecker.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/Algorithms/StringUtils.hpp"

#include <boost/filesystem.hpp>
#include <optional>
#include <vector>

namespace fs = boost::filesystem;

namespace Slic3r::Biz::AppInstance {

AbstractAppInstanceMessageHandler::AbstractAppInstanceMessageHandler(
    Platform::IMainThreadDispatcher& dispatcher
) :
    m_dispatcher{dispatcher}
{
    m_message_handlers["CLI"] = [this](const Message& message) //
    { handle_message_type_cli(message.data, message.format); };
    m_message_handlers["LOGIN"] = [this](const Message& message)
    { handle_message_type_login(message.data); };
    m_message_handlers["STORE_READ"] = [this](const Message& message)
    { handle_message_type_store_read(message.data); };
    m_message_handlers["OTHER_CLOSING"] = [this](const Message& message)
    { handle_message_type_other_closed(message.data); };
    m_message_handlers["BACKUP_ID_REQUEST"] = [this](const Message& message)
    { handle_message_type_request_backup_id(message.data); };
    m_message_handlers["BACKUP_ID_ANSWER"] = [this](const Message& message)
    { handle_message_type_backup_id(message.data); };
}

AbstractAppInstanceMessageHandler::~AbstractAppInstanceMessageHandler()
{
    SPDLOG_DEBUG(__FUNCTION__);
    ASSERT(
        m_dispatcher.is_closed(),
        "There must be no queued events (not even in the future),"
        " because they may remember the address of this instance!"
    );
}

void AbstractAppInstanceMessageHandler::handle_message(const std::string& message)
{
    ASSERT(this != nullptr);
    SPDLOG_INFO("Message from another instance {}", redact_app_urls(message));
    // message in format { "type" : "TYPE", "data" : "data" }, see compose_message_json()
    const std::optional<Message> parsed = parse_message_json(message);
    if (!parsed) {
        SPDLOG_ERROR("Could not parse other instance message: {}", redact_app_urls(message));
        return;
    }
    const std::string& type = parsed->type;

    DEBUG_ASSERT(!type.empty());
    DEBUG_ASSERT(
        m_message_handlers.find(type) != m_message_handlers.end(),
        "Message type that has no handler callback set."
    );
    if (m_message_handlers.find(type) != m_message_handlers.end()) {
        m_message_handlers[type](*parsed);
    }
}

void AbstractAppInstanceMessageHandler::
    handle_message_type_cli(const std::string& data, int message_format)
{
    SPDLOG_INFO(__FUNCTION__);
    const bool is_primary =
        Biz::Platform::PlatformServices::instance().single_instance_checker().is_primary_instance();
    // Note: login URLs (prusaslicer://login) are handled on EVERY instance, because the login code
    // must reach the instance that initiated the login (which may not be the primary). File paths
    // and prusaslicer://open are single-instance actions and are handled only on the primary.
    const std::optional<std::vector<std::string>> args = decode_forwarded_inputs(data);
    if (!args) {
        SPDLOG_ERROR(
            "message from other instance is incorrectly formatted: {}", redact_app_urls(data)
        );
        return;
    }
    ForwardedInputs inputs = sort_forwarded_inputs(*args, message_format);
    for (const std::string& url : inputs.login_urls) {
        dispatch_login(url);
    }
    if (is_primary && !inputs.login_urls.empty()) {
        multicast_message("LOGIN", data);
    }
    // Everything below is a single-instance action - only the primary instance acts on it.
    if (!is_primary) {
        return;
    }
    if (!inputs.files.empty()) {
        std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
        m_dispatcher.dispatch_on_main_thread(
            [this, paths = std::move(inputs.files)]()
            {
                invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                    [&paths](auto* listener) { listener->on_open_models(paths); }
                );
            }
        );
    }
    if (!inputs.open_urls.empty()) {
        std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
        m_dispatcher.dispatch_on_main_thread(
            [this, downloads = std::move(inputs.open_urls)]()
            {
                invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                    [&downloads](auto* listener) { listener->on_download_models(downloads); }
                );
            }
        );
    }
}

void AbstractAppInstanceMessageHandler::handle_message_type_login(const std::string& data)
{
    std::vector<std::string> args;
    bool parsed = Algorithms::unescape_strings_cstyle(data, args);
    assert(parsed);
    if (!parsed) {
        SPDLOG_ERROR(
            "login message from other instance is incorrectly formatted: {}",
            redact_app_urls(data)
        );
        return;
    }
    for (const std::string& arg : args) {
        if (arg.rfind("prusaslicer://login", 0) == 0) {
            dispatch_login(arg);
            break;
        }
    }
}

void AbstractAppInstanceMessageHandler::dispatch_login(const std::string& url)
{
    std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
    m_dispatcher.dispatch_on_main_thread(
        [this, url]()
        {
            invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                [url](auto* listener) { listener->on_login_data(url); }
            );
        }
    );
}

void AbstractAppInstanceMessageHandler::handle_message_type_store_read(const std::string& data)
{
    std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
    m_dispatcher.dispatch_on_main_thread(
        [this]()
        {
            invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                [](auto* listener) { listener->on_read_token_store_message(); }
            );
        }
    );
}

void AbstractAppInstanceMessageHandler::handle_message_type_other_closed(const std::string& data)
{
    SPDLOG_INFO(__FUNCTION__);
    // is_another_running does acquire lockfile if available
    if (!Biz::Platform::PlatformServices::instance().single_instance_checker().is_another_running())
    {
        on_becoming_primary_instance();
    }
}

void AbstractAppInstanceMessageHandler::handle_message_type_request_backup_id(
    const std::string& data
)
{
    std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
    m_dispatcher.dispatch_on_main_thread(
        [this]()
        {
            invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                [](auto* listener) { listener->on_backup_id_requested(); }
            );
        }
    );
}

void AbstractAppInstanceMessageHandler::handle_message_type_backup_id(const std::string& data)
{
    std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
    m_dispatcher.dispatch_on_main_thread(
        [this, data]() // We should rather copy data to main thread
        {
            invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                [&](auto* listener) { listener->on_backup_id_provided(data); }
            );
        }
    );
}

void AbstractAppInstanceMessageHandler::dispatch_go_to_front()
{
    std::lock_guard<std::mutex> lock(m_dispatcher_mutex);
    m_dispatcher.dispatch_on_main_thread(
        [this]()
        {
            invoke_listeners<Platform::IAppInstanceMessageContentListener>(
                [](auto* listener) { listener->on_app_go_front(); }
            );
        }
    );
}

} // namespace Slic3r::Biz::AppInstance
