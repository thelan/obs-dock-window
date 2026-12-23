#pragma once

#include <obs.hpp>

#include <QDockWidget>
#include <QString>

/* Common base for every dock living in the Dock Window.
 * Each dock has a kind ("canvas", "browser", "mixer", "stats"), a stable id
 * (used as Qt objectName so saveState/restoreState can find it) and a title. */
class BaseDock : public QDockWidget {
	Q_OBJECT

public:
	BaseDock(const QString &kind, const QString &id, const QString &title, QWidget *parent);

	QString Kind() const { return kind; }
	QString Id() const { return id; }

	/* Type specific parameters, stored in the "params" object of the dock */
	virtual void SaveParams(obs_data_t *params) const { (void)params; }

	/* Release OBS / CEF resources. Called before OBS shuts down or when the
	 * dock is removed. Must be safe to call more than once. */
	virtual void Shutdown() {}

	void SetLocked(bool locked);

	/* replace the title bar with an empty widget (layout and features kept) */
	void SetTitleBarHidden(bool hidden);

private:
	QString kind;
	QString id;
};
