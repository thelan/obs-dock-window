#pragma once

#include "base-dock.hpp"

#include <QPointer>

class QCefWidget;

/* Browser panels use obs-browser's QCef API (same as OBS custom browser
 * docks). The cookie store of the current OBS profile is reused, so a chat
 * you are logged in to in OBS is logged in here too. */
bool BrowserPanelsAvailable();
void BrowserPanelsInit();
void BrowserPanelsShutdown();

class BrowserDock : public BaseDock {
	Q_OBJECT

public:
	BrowserDock(const QString &id, const QString &title, const QString &url, QWidget *parent);

	void SaveParams(obs_data_t *params) const override;
	void Shutdown() override;

	QString Url() const { return url; }
	void SetUrl(const QString &url);
	void Reload();

private:
	QString url;
	QPointer<QCefWidget> browser;
};
