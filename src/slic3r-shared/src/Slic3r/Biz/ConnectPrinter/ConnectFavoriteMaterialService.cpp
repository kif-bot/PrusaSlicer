#include "Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterialService.hpp"

#include "Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterials.hpp"
#include "Slic3r/Biz/Network/IHttp.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"
#include "Slic3r/Biz/UserAccount/UserAccountInteractor.hpp"

#include "Slic3r/Log.hpp"

#include <algorithm>
#include <memory>
#include <optional>

namespace Slic3r::Biz::ConnectPrinter {

ConnectFavoriteMaterialService::ConnectFavoriteMaterialService(
    UserAccount::UserAccountInteractor& user_account_interactor
) :
    m_user_account_interactor(user_account_interactor)
{}

const std::vector<std::string>& ConnectFavoriteMaterialService::favorite_material_uuids() const
{
    return m_uuids;
}

bool ConnectFavoriteMaterialService::is_favorite(const std::string& material_uuid) const
{
    return std::ranges::find(m_uuids, material_uuid) != m_uuids.end();
}

void ConnectFavoriteMaterialService::on_logged_out()
{
    ++m_session_generation;
    m_refresh_in_flight = false;
    m_refresh_pending   = false;
    apply({});
}

void ConnectFavoriteMaterialService::request_refresh()
{
    if (m_user_account_interactor.access_token().empty()
        || Network::ServiceConfig::instance().connect_graphql_url().empty())
    {
        return;
    }
    if (m_refresh_in_flight) {
        m_refresh_pending = true;
        return;
    }
    m_refresh_in_flight = true;
    fetch();
}

void ConnectFavoriteMaterialService::fetch()
{
    m_requests.start(
        Network::IHttp::RequestMethod::Post,
        Network::ServiceConfig::instance().connect_graphql_url(),
        [access_token = m_user_account_interactor.access_token()](Network::IHttp& http)
        {
            http.header("Authorization", "Bearer " + access_token)
                .header("Content-Type", "application/json")
                .set_post_body(favorite_materials_request_body());
        },
        [this, generation = m_session_generation](Network::HttpRequestJobs::Response response)
        {
            if (!response.completed && !response.cancelled) {
                SPDLOG_ERROR(
                    "Connect favorite materials request failed. Status: {}, Error: {}",
                    response.http_status,
                    response.error
                );
            }
            if (generation != m_session_generation) {
                return;
            }
            if (response.completed) {
                if (std::optional<std::vector<std::string>> uuids =
                        parse_favorite_materials(response.body))
                {
                    apply(std::move(*uuids));
                }
            }
            on_fetch_finished();
        },
        [](Network::IHttp::Retry retry, bool&)
        {
            SPDLOG_INFO(
                "Retry attempt {}: {} ms to next attempt",
                retry.attempt,
                retry.ms_to_next_attempt
            );
        }
    );
}

void ConnectFavoriteMaterialService::on_fetch_finished()
{
    m_refresh_in_flight = false;
    if (m_refresh_pending) {
        m_refresh_pending = false;
        request_refresh();
    }
}

void ConnectFavoriteMaterialService::apply(std::vector<std::string> uuids)
{
    if (uuids == m_uuids) {
        return;
    }
    m_uuids = std::move(uuids);
    invoke_listeners<IConnectFavoriteMaterialsListener>(
        [](IConnectFavoriteMaterialsListener* l) { l->on_connect_favorite_materials_changed(); }
    );
}

} // namespace Slic3r::Biz::ConnectPrinter
