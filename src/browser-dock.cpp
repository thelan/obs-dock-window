#include "browser-dock.hpp"
#include "browser-panel.hpp"

#include <obs-frontend-api.h>
#include <plugin-support.h>
#include <util/config-file.h>

#include <QLabel>

static QCef *cef = nullptr;
static QCefCookieManager *cookies = nullptr;

bool BrowserPanelsAvailable()
{
	return cef != nullptr;
}

void BrowserPanelsInit()
{
	if (cef)
		return;

	cef = obs_browser_init_panel();
	if (!cef) {
		obs_log(LOG_WARNING, "obs-browser panels not available, browser docks disabled");
		return;
	}
	cef->init_browser();
	cef->wait_for_browser_init();

	/* share OBS' per-profile panel cookies (same path as the frontend uses) */
	std::string path = "obs_profile_cookies/";
	config_t *profile = obs_frontend_get_profile_config();
	const char *cookieId = profile ? config_get_string(profile, "Panels", "CookieId") : nullptr;
	path += (cookieId && *cookieId) ? cookieId : "dock-window";
	cookies = cef->create_cookie_manager(path);
}

void BrowserPanelsShutdown()
{
	if (cookies) {
		cookies->FlushStore();
		delete cookies;
		cookies = nullptr;
	}
	delete cef;
	cef = nullptr;
}

BrowserDock::BrowserDock(const QString &id, const QString &title, const QString &url_, QWidget *parent)
	: BaseDock(QStringLiteral("browser"), id, title, parent),
	  url(url_)
{
	if (!cef) {
		auto *label = new QLabel(QStringLiteral("Browser panels are not available (obs-browser missing)."), this);
		label->setAlignment(Qt::AlignCenter);
		label->setWordWrap(true);
		setWidget(label);
		return;
	}

	browser = cef->create_widget(this, url.toUtf8().constData(), cookies);
	setWidget(browser);
}

void BrowserDock::SaveParams(obs_data_t *params) const
{
	obs_data_set_string(params, "url", url.toUtf8().constData());
}

void BrowserDock::SetUrl(const QString &url_)
{
	url = url_;
	if (browser)
		browser->setURL(url.toUtf8().constData());
}

void BrowserDock::Reload()
{
	if (browser)
		browser->reloadPage();
}

void BrowserDock::Shutdown()
{
	if (browser) {
		browser->closeBrowser();
		delete browser;
	}
}
