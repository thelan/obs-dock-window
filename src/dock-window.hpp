#pragma once

#include <obs.hpp>

#include <QList>
#include <QMainWindow>

class BaseDock;
class DockWindowManager;
class QLabel;
class QMenu;

/* Separate top-level window (e.g. on a second monitor) holding its own set
 * of docks: canvas previews / projectors, browser panels, mixer, stats.
 * Several of them can exist, they are owned by the DockWindowManager. */
class DockWindow : public QMainWindow {
	Q_OBJECT

public:
	DockWindow(DockWindowManager *manager, const QString &id, const QString &name, QWidget *parent);
	~DockWindow() override;

	QString Id() const { return id; }
	QString Name() const { return windowTitle(); }
	void SetName(const QString &name) { setWindowTitle(name); }

	/* restore from / serialize to one entry of the "windows" array */
	void Load(obs_data_t *data);
	void Serialize(obs_data_t *data) const;
	void Shutdown();

	/* used by the manager to move docks between windows */
	BaseDock *CreateDock(const QString &kind, const QString &id, const QString &title, obs_data_t *params);
	void PlaceNewDock(BaseDock *dock);
	void DetachDock(BaseDock *dock);
	const QList<BaseDock *> &Docks() const { return docks; }

	/* per-window display options, saved in the config */
	bool AlwaysOnTop() const { return alwaysOnTop; }
	void SetAlwaysOnTop(bool onTop);
	bool ChromeHidden() const { return chromeHidden; }
	void SetChromeHidden(bool hidden);
	bool Frameless() const { return frameless; }
	void SetFrameless(bool frameless);

	/* checkable actions for the options above (menus, right-click) */
	void AddOptionActions(QMenu *menu);

signals:
	void VisibilityChanged(bool visible);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	bool eventFilter(QObject *obj, QEvent *event) override;

private:
	void AddNewDock(const QString &kind, const QString &defaultTitle, obs_data_t *params);
	void RemoveDock(BaseDock *dock);
	void SetLocked(bool locked);
	void UpdatePlaceholder();
	void RequestSave();
	void SetWindowFlagKeepVisible(Qt::WindowType flag, bool on);
	Qt::Edges ResizeEdgesAt(const QPoint &pos) const;
	void UpdateResizeCursor(Qt::Edges edges);

	void FillAddMenu();
	void FillDocksMenu();
	void FillWindowMenu();
	void AddCustomBrowser();

	DockWindowManager *manager;
	QString id;
	QMenu *addMenu;
	QMenu *docksMenu;
	QMenu *windowMenu;
	QLabel *placeholder;
	QList<BaseDock *> docks;
	bool locked = false;
	bool alwaysOnTop = false;
	bool chromeHidden = false;
	bool frameless = false;
	bool resizeCursor = false;
	bool changingFlags = false;
	bool shutdown = false;
};
