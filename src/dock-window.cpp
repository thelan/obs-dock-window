#include "dock-window.hpp"
#include "window-manager.hpp"

#include "browser-dock.hpp"
#include "canvas-dock.hpp"
#include "mixer-dock.hpp"
#include "stats-dock.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/config-file.h>
#include <util/platform.h>
#include <util/util.hpp>

#include <QAction>
#include <QApplication>
#include <QMouseEvent>
#include <QWindow>
#include <QContextMenuEvent>
#include <QHideEvent>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QUuid>

#include <algorithm>
#include <utility>
#include <vector>

/* resize border kept around a window without title bar */
static constexpr int kResizeBorder = 5;

static QString NewId()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

DockWindow::DockWindow(DockWindowManager *manager_, const QString &id_, const QString &name, QWidget *parent)
	: QMainWindow(parent, Qt::Window),
	  manager(manager_),
	  id(id_)
{
	setWindowTitle(name);
	setObjectName(QStringLiteral("DockWindow-") + id);
	setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks |
		       QMainWindow::GroupedDragging);
	setDockNestingEnabled(true);

	/* placeholder shown while the window has no dock; hidden otherwise
	 * so the dock areas take the full window */
	placeholder = new QLabel(QStringLiteral("Use the Add menu to add canvas previews, browser panels (chat),\n"
						"an audio mixer or stats. Drag dock title bars to arrange them."),
				 this);
	placeholder->setAlignment(Qt::AlignCenter);
	setCentralWidget(placeholder);

	addMenu = menuBar()->addMenu(QStringLiteral("&Add"));
	docksMenu = menuBar()->addMenu(QStringLiteral("&Docks"));
	windowMenu = menuBar()->addMenu(QStringLiteral("&Window"));
	connect(addMenu, &QMenu::aboutToShow, this, &DockWindow::FillAddMenu);
	connect(docksMenu, &QMenu::aboutToShow, this, &DockWindow::FillDocksMenu);
	connect(windowMenu, &QMenu::aboutToShow, this, &DockWindow::FillWindowMenu);

	resize(1280, 720);
}

DockWindow::~DockWindow()
{
	Shutdown();
}

void DockWindow::RequestSave()
{
	if (!shutdown)
		manager->Save();
}

void DockWindow::showEvent(QShowEvent *event)
{
	QMainWindow::showEvent(event);
	if (!shutdown && !changingFlags && !event->spontaneous()) {
		emit VisibilityChanged(true);
		RequestSave();
	}
}

void DockWindow::hideEvent(QHideEvent *event)
{
	QMainWindow::hideEvent(event);
	/* spontaneous = minimized by the window system, not closed */
	if (!shutdown && !changingFlags && !event->spontaneous()) {
		emit VisibilityChanged(false);
		RequestSave();
	}
}

void DockWindow::contextMenuEvent(QContextMenuEvent *event)
{
	/* right-click on a dock without its own context menu (canvas previews,
	 * stats, mixer, empty area). This is how the menu bar comes back when
	 * it is hidden. Browser panels keep their own web context menu. */
	QMenu menu(this);
	AddOptionActions(&menu);
	if (chromeHidden) {
		menu.addSeparator();
		menu.addMenu(addMenu);
		menu.addMenu(docksMenu);
		menu.addMenu(windowMenu);
	}
	menu.exec(event->globalPos());
}

/* ------------------------------------------------------------------------ */
/* Display options                                                            */

void DockWindow::SetWindowFlagKeepVisible(Qt::WindowType flag, bool on)
{
	if (bool(windowFlags() & flag) == on)
		return;

	/* changing window flags hides the window, show it again */
	bool wasVisible = isVisible();
	changingFlags = true;
	setWindowFlag(flag, on);
	if (wasVisible && !isVisible())
		show();
	changingFlags = false;
}

void DockWindow::SetAlwaysOnTop(bool onTop)
{
	alwaysOnTop = onTop;
	SetWindowFlagKeepVisible(Qt::WindowStaysOnTopHint, onTop);
}

void DockWindow::SetFrameless(bool frameless_)
{
	if (frameless_ != frameless) {
		/* Alt+drag is caught application wide, the press goes to the
		 * child widget under the mouse (canvas display, mixer, ...) */
		if (frameless_)
			qApp->installEventFilter(this);
		else
			qApp->removeEventFilter(this);
	}
	frameless = frameless_;
	SetWindowFlagKeepVisible(Qt::FramelessWindowHint, frameless);

	/* a frameless window has no border to grab: keep a thin one of our
	 * own, owned by this widget so canvas / browser surfaces (native
	 * child windows) never cover it */
	int margin = frameless ? kResizeBorder : 0;
	setContentsMargins(margin, margin, margin, margin);
	setMouseTracking(frameless);
	if (!frameless)
		UpdateResizeCursor({});
}

Qt::Edges DockWindow::ResizeEdgesAt(const QPoint &pos) const
{
	if (!frameless || isMaximized() || isFullScreen())
		return {};

	/* corners are a bit larger so they are easier to grab */
	const int edge = kResizeBorder;
	const int corner = kResizeBorder * 4;
	bool left = pos.x() < edge, right = pos.x() >= width() - edge;
	bool top = pos.y() < edge, bottom = pos.y() >= height() - edge;
	if (!left && !right && !top && !bottom)
		return {};

	Qt::Edges edges;
	if (left || (pos.x() < corner && (top || bottom)))
		edges |= Qt::LeftEdge;
	if (right || (pos.x() >= width() - corner && (top || bottom)))
		edges |= Qt::RightEdge;
	if (top || (pos.y() < corner && (left || right)))
		edges |= Qt::TopEdge;
	if (bottom || (pos.y() >= height() - corner && (left || right)))
		edges |= Qt::BottomEdge;
	return edges;
}

void DockWindow::UpdateResizeCursor(Qt::Edges edges)
{
	if (!edges) {
		if (resizeCursor) {
			unsetCursor();
			resizeCursor = false;
		}
		return;
	}

	Qt::CursorShape shape;
	if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge))
		shape = Qt::SizeFDiagCursor;
	else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge))
		shape = Qt::SizeBDiagCursor;
	else if (edges & (Qt::LeftEdge | Qt::RightEdge))
		shape = Qt::SizeHorCursor;
	else
		shape = Qt::SizeVerCursor;
	setCursor(shape);
	resizeCursor = true;
}

bool DockWindow::eventFilter(QObject *obj, QEvent *event)
{
	if (frameless && obj == this && event->type() == QEvent::Leave)
		UpdateResizeCursor({});

	if (frameless && event->type() == QEvent::MouseMove) {
		auto *mouse = static_cast<QMouseEvent *>(event);
		auto *widget = qobject_cast<QWidget *>(obj);
		/* border belongs to this widget; anything else (children) resets */
		if (widget == this && mouse->buttons() == Qt::NoButton)
			UpdateResizeCursor(ResizeEdgesAt(mouse->position().toPoint()));
		else if (widget && widget != this && widget->window() == this)
			UpdateResizeCursor({});
	}

	if (frameless && event->type() == QEvent::MouseButtonPress) {
		auto *mouse = static_cast<QMouseEvent *>(event);
		auto *widget = qobject_cast<QWidget *>(obj);
		if (widget == this && mouse->button() == Qt::LeftButton && windowHandle()) {
			Qt::Edges edges = ResizeEdgesAt(mouse->position().toPoint());
			if (edges) {
				windowHandle()->startSystemResize(edges);
				return true;
			}
		}
		if ((mouse->modifiers() & Qt::AltModifier) && widget && widget->window() == this && windowHandle()) {
			if (mouse->button() == Qt::LeftButton) {
				windowHandle()->startSystemMove();
				return true;
			}
			if (mouse->button() == Qt::RightButton) {
				/* resize from the edge / corner nearest to the mouse */
				QPoint pos = mapFromGlobal(mouse->globalPosition().toPoint());
				Qt::Edges edges;
				edges |= pos.x() < width() / 3 ? Qt::LeftEdge
					 : pos.x() > width() * 2 / 3 ? Qt::RightEdge
								     : Qt::Edges();
				edges |= pos.y() < height() / 3 ? Qt::TopEdge
					 : pos.y() > height() * 2 / 3 ? Qt::BottomEdge
								      : Qt::Edges();
				if (!edges)
					edges = Qt::BottomEdge | Qt::RightEdge;
				windowHandle()->startSystemResize(edges);
				return true;
			}
		}
	}
	return QMainWindow::eventFilter(obj, event);
}

void DockWindow::SetChromeHidden(bool hidden)
{
	chromeHidden = hidden;
	menuBar()->setVisible(!hidden);
	for (BaseDock *dock : docks)
		dock->SetTitleBarHidden(hidden);
}

void DockWindow::AddOptionActions(QMenu *menu)
{
	QAction *onTop = menu->addAction(QStringLiteral("Always on top"));
	onTop->setCheckable(true);
	onTop->setChecked(alwaysOnTop);
	onTop->setToolTip(QStringLiteral("Keep this window above all other windows, including other applications."));
	connect(onTop, &QAction::toggled, this, [this](bool checked) {
		SetAlwaysOnTop(checked);
		RequestSave();
	});

	QAction *chrome = menu->addAction(QStringLiteral("Hide dock title bars and menu bar"));
	chrome->setCheckable(true);
	chrome->setChecked(chromeHidden);
	chrome->setToolTip(QStringLiteral("Hide the dock title bars and the Add / Docks / Window menu bar of this window. "
					  "Docks, layout and settings are kept. To show them again, right-click a "
					  "canvas preview, or use Tools > Dock Windows > Display options."));
	connect(chrome, &QAction::toggled, this, [this](bool checked) {
		SetChromeHidden(checked);
		RequestSave();
	});

	QAction *frame = menu->addAction(QStringLiteral("Hide window title bar (Alt+drag to move)"));
	frame->setCheckable(true);
	frame->setChecked(frameless);
	frame->setToolTip(QStringLiteral("Remove the title bar of this window. Resize it by dragging its thin border. "
					 "Hold Alt and drag with the left mouse button to move it, or with the right "
					 "mouse button to resize it. Alt+drag does not work over browser panels."));
	connect(frame, &QAction::toggled, this, [this](bool checked) {
		SetFrameless(checked);
		RequestSave();
	});

	menu->setToolTipsVisible(true);
}

/* ------------------------------------------------------------------------ */
/* Dock management                                                            */

BaseDock *DockWindow::CreateDock(const QString &kind, const QString &id, const QString &title, obs_data_t *params)
{
	BaseDock *dock = nullptr;

	if (kind == QLatin1String("canvas")) {
		CanvasTarget target = CanvasDock::TargetFromString(obs_data_get_string(params, "target"));
		bool isCanvas = target == CanvasTarget::Canvas;
		dock = new CanvasDock(
			id, title, target,
			QString::fromUtf8(obs_data_get_string(params, isCanvas ? "canvas_uuid" : "source_uuid")),
			QString::fromUtf8(obs_data_get_string(params, isCanvas ? "canvas_name" : "source_name")), this);
	} else if (kind == QLatin1String("browser")) {
		dock = new BrowserDock(id, title, QString::fromUtf8(obs_data_get_string(params, "url")), this);
	} else if (kind == QLatin1String("mixer")) {
		dock = new MixerDock(id, title, this);
	} else if (kind == QLatin1String("stats")) {
		dock = new StatsDock(id, title, this);
	} else {
		obs_log(LOG_WARNING, "unknown dock kind '%s', skipped", kind.toUtf8().constData());
		return nullptr;
	}

	dock->SetLocked(locked);
	dock->SetTitleBarHidden(chromeHidden);
	addDockWidget(Qt::LeftDockWidgetArea, dock);
	docks.append(dock);
	UpdatePlaceholder();
	return dock;
}

void DockWindow::AddNewDock(const QString &kind, const QString &defaultTitle, obs_data_t *params)
{
	bool ok = false;
	QString title = QInputDialog::getText(this, QStringLiteral("Add dock"), QStringLiteral("Dock title:"),
					      QLineEdit::Normal, defaultTitle, &ok);
	if (!ok)
		return;
	if (title.trimmed().isEmpty())
		title = defaultTitle;

	BaseDock *dock = CreateDock(kind, NewId(), title.trimmed(), params);
	if (!dock)
		return;
	PlaceNewDock(dock);
	RequestSave();
}

void DockWindow::PlaceNewDock(BaseDock *dock)
{
	/* first dock fills the window, next ones get tabbed with the last
	 * visible docked one */
	for (int i = int(docks.size()) - 1; i >= 0; i--) {
		BaseDock *other = docks.at(i);
		if (other != dock && other->isVisible() && !other->isFloating()) {
			tabifyDockWidget(other, dock);
			break;
		}
	}
	dock->show();
	dock->raise();
}

void DockWindow::DetachDock(BaseDock *dock)
{
	docks.removeOne(dock);
	dock->Shutdown();
	removeDockWidget(dock);
	dock->deleteLater();
	UpdatePlaceholder();
}

void DockWindow::RemoveDock(BaseDock *dock)
{
	auto answer = QMessageBox::question(this, QStringLiteral("Remove dock"),
					    QStringLiteral("Remove \"%1\" from \"%2\"?").arg(dock->windowTitle(), Name()));
	if (answer != QMessageBox::Yes)
		return;

	DetachDock(dock);
	RequestSave();
}

void DockWindow::SetLocked(bool locked_)
{
	locked = locked_;
	for (BaseDock *dock : docks)
		dock->SetLocked(locked);
}

void DockWindow::UpdatePlaceholder()
{
	placeholder->setVisible(docks.isEmpty());
}

/* ------------------------------------------------------------------------ */
/* Menus                                                                      */

static std::vector<std::pair<QString, QString>> ListSources(bool scenes)
{
	/* (name, uuid), sorted by name */
	std::vector<std::pair<QString, QString>> list;

	if (scenes) {
		obs_enum_scenes(
			[](void *param, obs_source_t *source) {
				/* obs_enum_scenes also lists groups */
				if (obs_source_is_group(source))
					return true;
				auto *out = static_cast<std::vector<std::pair<QString, QString>> *>(param);
				out->emplace_back(QString::fromUtf8(obs_source_get_name(source)),
						  QString::fromUtf8(obs_source_get_uuid(source)));
				return true;
			},
			&list);
	} else {
		obs_enum_sources(
			[](void *param, obs_source_t *source) {
				if (!(obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO))
					return true;
				auto *out = static_cast<std::vector<std::pair<QString, QString>> *>(param);
				out->emplace_back(QString::fromUtf8(obs_source_get_name(source)),
						  QString::fromUtf8(obs_source_get_uuid(source)));
				return true;
			},
			&list);
	}

	std::sort(list.begin(), list.end(),
		  [](const auto &a, const auto &b) { return a.first.localeAwareCompare(b.first) < 0; });
	return list;
}

void DockWindow::FillAddMenu()
{
	addMenu->clear();

	/* ---- canvas ---- */
	QMenu *canvas = addMenu->addMenu(QStringLiteral("Canvas preview"));

	auto addCanvas = [this](CanvasTarget target, const QString &uuid, const QString &name,
				const QString &defaultTitle) {
		OBSDataAutoRelease params = obs_data_create();
		bool isCanvas = target == CanvasTarget::Canvas;
		obs_data_set_string(params, "target", CanvasDock::TargetToString(target));
		obs_data_set_string(params, isCanvas ? "canvas_uuid" : "source_uuid", uuid.toUtf8().constData());
		obs_data_set_string(params, isCanvas ? "canvas_name" : "source_name", name.toUtf8().constData());
		AddNewDock(QStringLiteral("canvas"), defaultTitle, params);
	};

	connect(canvas->addAction(QStringLiteral("Program (output)")), &QAction::triggered, this,
		[addCanvas]() { addCanvas(CanvasTarget::Program, {}, {}, QStringLiteral("Program")); });
	connect(canvas->addAction(QStringLiteral("Preview (studio mode)")), &QAction::triggered, this,
		[addCanvas]() { addCanvas(CanvasTarget::Preview, {}, {}, QStringLiteral("Preview")); });
	canvas->addSeparator();

	/* extra canvases (OBS 31+ multi-canvas, e.g. vertical plugins) */
	QMenu *canvases = canvas->addMenu(QStringLiteral("Other canvas output"));
	std::vector<OBSCanvas> extraCanvases;
	obs_enum_canvases(
		[](void *param, obs_canvas_t *c) {
			if ((obs_canvas_get_flags(c) & MAIN) || !obs_canvas_has_video(c))
				return true;
			static_cast<std::vector<OBSCanvas> *>(param)->emplace_back(c);
			return true;
		},
		&extraCanvases);
	for (auto &c : extraCanvases) {
		QString name = QString::fromUtf8(obs_canvas_get_name(c));
		QString uuid = QString::fromUtf8(obs_canvas_get_uuid(c));
		connect(canvases->addAction(name), &QAction::triggered, this,
			[addCanvas, name, uuid]() { addCanvas(CanvasTarget::Canvas, uuid, name, name); });
	}
	canvases->setEnabled(!canvases->isEmpty());

	QMenu *scenes = canvas->addMenu(QStringLiteral("Scene"));
	for (auto &[name, uuid] : ListSources(true))
		connect(scenes->addAction(name), &QAction::triggered, this,
			[addCanvas, name, uuid]() { addCanvas(CanvasTarget::Source, uuid, name, name); });
	for (auto &c : extraCanvases) {
		std::vector<std::pair<QString, QString>> list;
		obs_canvas_enum_scenes(
			c,
			[](void *param, obs_source_t *source) {
				if (obs_source_is_group(source))
					return true;
				static_cast<std::vector<std::pair<QString, QString>> *>(param)->emplace_back(
					QString::fromUtf8(obs_source_get_name(source)),
					QString::fromUtf8(obs_source_get_uuid(source)));
				return true;
			},
			&list);
		if (list.empty())
			continue;
		scenes->addSection(QString::fromUtf8(obs_canvas_get_name(c)));
		for (auto &[name, uuid] : list)
			connect(scenes->addAction(name), &QAction::triggered, this,
				[addCanvas, name, uuid]() { addCanvas(CanvasTarget::Source, uuid, name, name); });
	}
	scenes->setEnabled(!scenes->isEmpty());

	QMenu *sources = canvas->addMenu(QStringLiteral("Source"));
	for (auto &[name, uuid] : ListSources(false))
		connect(sources->addAction(name), &QAction::triggered, this,
			[addCanvas, name, uuid]() { addCanvas(CanvasTarget::Source, uuid, name, name); });
	sources->setEnabled(!sources->isEmpty());

	/* ---- browser ---- */
	QMenu *browser = addMenu->addMenu(QStringLiteral("Browser panel"));
	browser->setEnabled(BrowserPanelsAvailable());
	connect(browser->addAction(QStringLiteral("Custom URL...")), &QAction::triggered, this,
		&DockWindow::AddCustomBrowser);

	/* copies of the custom browser docks configured in OBS */
	config_t *userConfig = obs_frontend_get_user_config();
	const char *json = userConfig ? config_get_string(userConfig, "BasicWindow", "ExtraBrowserDocks") : nullptr;
	if (json && *json) {
		std::string wrapped = std::string("{\"docks\":") + json + "}";
		OBSDataAutoRelease data = obs_data_create_from_json(wrapped.c_str());
		OBSDataArrayAutoRelease array = data ? obs_data_get_array(data, "docks") : nullptr;
		size_t count = array ? obs_data_array_count(array) : 0;
		if (count)
			browser->addSection(QStringLiteral("Copy of OBS browser dock"));
		for (size_t i = 0; i < count; i++) {
			OBSDataAutoRelease item = obs_data_array_item(array, i);
			QString title = QString::fromUtf8(obs_data_get_string(item, "title"));
			QString url = QString::fromUtf8(obs_data_get_string(item, "url"));
			QAction *action = browser->addAction(title);
			action->setToolTip(url);
			connect(action, &QAction::triggered, this, [this, title, url]() {
				OBSDataAutoRelease params = obs_data_create();
				obs_data_set_string(params, "url", url.toUtf8().constData());
				AddNewDock(QStringLiteral("browser"), title, params);
			});
		}
	}

	/* ---- others ---- */
	connect(addMenu->addAction(QStringLiteral("Audio mixer")), &QAction::triggered, this, [this]() {
		OBSDataAutoRelease params = obs_data_create();
		AddNewDock(QStringLiteral("mixer"), QStringLiteral("Audio Mixer"), params);
	});
	connect(addMenu->addAction(QStringLiteral("Stats")), &QAction::triggered, this, [this]() {
		OBSDataAutoRelease params = obs_data_create();
		AddNewDock(QStringLiteral("stats"), QStringLiteral("Stats"), params);
	});
}

void DockWindow::AddCustomBrowser()
{
	bool ok = false;
	QString url = QInputDialog::getText(this, QStringLiteral("Browser panel"),
					    QStringLiteral("URL (e.g. https://www.twitch.tv/popout/<channel>/chat):"),
					    QLineEdit::Normal, QStringLiteral("https://"), &ok);
	if (!ok || url.trimmed().isEmpty())
		return;

	OBSDataAutoRelease params = obs_data_create();
	obs_data_set_string(params, "url", url.trimmed().toUtf8().constData());
	AddNewDock(QStringLiteral("browser"), QStringLiteral("Browser"), params);
}

void DockWindow::FillDocksMenu()
{
	docksMenu->clear();

	for (BaseDock *dock : docks)
		docksMenu->addAction(dock->toggleViewAction());

	if (!docks.isEmpty())
		docksMenu->addSeparator();

	QMenu *rename = docksMenu->addMenu(QStringLiteral("Rename"));
	QMenu *remove = docksMenu->addMenu(QStringLiteral("Remove"));
	QMenu *browsers = docksMenu->addMenu(QStringLiteral("Browser panels"));
	rename->setEnabled(!docks.isEmpty());
	remove->setEnabled(!docks.isEmpty());

	for (BaseDock *dock : docks) {
		QPointer<BaseDock> ptr(dock);
		connect(rename->addAction(dock->windowTitle()), &QAction::triggered, this, [this, ptr]() {
			if (!ptr)
				return;
			bool ok = false;
			QString title = QInputDialog::getText(this, QStringLiteral("Rename dock"),
							      QStringLiteral("Dock title:"), QLineEdit::Normal,
							      ptr->windowTitle(), &ok);
			if (ok && !title.trimmed().isEmpty() && ptr) {
				ptr->setWindowTitle(title.trimmed());
				RequestSave();
			}
		});
		connect(remove->addAction(dock->windowTitle()), &QAction::triggered, this, [this, ptr]() {
			if (ptr)
				RemoveDock(ptr);
		});

		if (auto *bd = qobject_cast<BrowserDock *>(dock)) {
			QPointer<BrowserDock> bptr(bd);
			QMenu *sub = browsers->addMenu(dock->windowTitle());
			connect(sub->addAction(QStringLiteral("Reload")), &QAction::triggered, this, [bptr]() {
				if (bptr)
					bptr->Reload();
			});
			connect(sub->addAction(QStringLiteral("Change URL...")), &QAction::triggered, this,
				[this, bptr]() {
					if (!bptr)
						return;
					bool ok = false;
					QString url = QInputDialog::getText(this, QStringLiteral("Browser panel"),
									    QStringLiteral("URL:"), QLineEdit::Normal,
									    bptr->Url(), &ok);
					if (ok && !url.trimmed().isEmpty() && bptr) {
						bptr->SetUrl(url.trimmed());
						RequestSave();
					}
				});
		}
	}
	browsers->setEnabled(!browsers->isEmpty());

	/* move a dock to another (or a new) window */
	QMenu *move = docksMenu->addMenu(QStringLiteral("Move to window"));
	move->setEnabled(!docks.isEmpty());
	for (BaseDock *dock : docks) {
		QPointer<BaseDock> ptr(dock);
		QMenu *sub = move->addMenu(dock->windowTitle());
		for (DockWindow *target : manager->Windows()) {
			if (target == this)
				continue;
			QPointer<DockWindow> tptr(target);
			connect(sub->addAction(target->Name()), &QAction::triggered, this, [this, ptr, tptr]() {
				if (ptr && tptr)
					manager->MoveDock(this, ptr, tptr);
			});
		}
		if (!sub->isEmpty())
			sub->addSeparator();
		connect(sub->addAction(QStringLiteral("New window...")), &QAction::triggered, this, [this, ptr]() {
			if (!ptr)
				return;
			if (DockWindow *target = manager->NewWindowPrompt(this))
				manager->MoveDock(this, ptr, target);
		});
	}

	docksMenu->addSeparator();
	QAction *lock = docksMenu->addAction(QStringLiteral("Lock docks"));
	lock->setCheckable(true);
	lock->setChecked(locked);
	connect(lock, &QAction::toggled, this, [this](bool checked) {
		SetLocked(checked);
		RequestSave();
	});
}

void DockWindow::FillWindowMenu()
{
	windowMenu->clear();

	connect(windowMenu->addAction(QStringLiteral("Rename window...")), &QAction::triggered, this,
		[this]() { manager->RenameWindowPrompt(this); });
	connect(windowMenu->addAction(QStringLiteral("New window...")), &QAction::triggered, this,
		[this]() { manager->NewWindowPrompt(this); });
	connect(windowMenu->addAction(QStringLiteral("Delete this window...")), &QAction::triggered, this,
		[this]() { manager->DeleteWindowPrompt(this); });

	windowMenu->addSection(QStringLiteral("Display"));
	AddOptionActions(windowMenu);

	windowMenu->addSection(QStringLiteral("Windows"));
	for (DockWindow *window : manager->Windows()) {
		QAction *action = windowMenu->addAction(window->Name());
		action->setCheckable(true);
		action->setChecked(window->isVisible());
		action->setEnabled(window != this);
		QPointer<DockWindow> ptr(window);
		connect(action, &QAction::toggled, this, [this, ptr](bool checked) {
			if (ptr)
				manager->SetWindowVisible(ptr, checked);
		});
	}
}

/* ------------------------------------------------------------------------ */
/* Persistence                                                                */

void DockWindow::Load(obs_data_t *data)
{
	if (!data) {
		UpdatePlaceholder();
		return;
	}

	locked = obs_data_get_bool(data, "locked");
	alwaysOnTop = obs_data_get_bool(data, "always_on_top");
	chromeHidden = obs_data_get_bool(data, "hide_chrome");
	bool loadFrameless = obs_data_get_bool(data, "frameless");

	OBSDataArrayAutoRelease array = obs_data_get_array(data, "docks");
	size_t count = array ? obs_data_array_count(array) : 0;
	for (size_t i = 0; i < count; i++) {
		OBSDataAutoRelease item = obs_data_array_item(array, i);
		OBSDataAutoRelease params = obs_data_get_obj(item, "params");
		if (!params)
			params = obs_data_create();
		QString dockId = QString::fromUtf8(obs_data_get_string(item, "id"));
		if (dockId.isEmpty())
			dockId = NewId();
		CreateDock(QString::fromUtf8(obs_data_get_string(item, "kind")), dockId,
			   QString::fromUtf8(obs_data_get_string(item, "title")), params);
	}

	const char *geometry = obs_data_get_string(data, "geometry");
	if (geometry && *geometry)
		restoreGeometry(QByteArray::fromBase64(geometry));
	const char *state = obs_data_get_string(data, "state");
	if (state && *state)
		restoreState(QByteArray::fromBase64(state));

	UpdatePlaceholder();
	SetAlwaysOnTop(alwaysOnTop);
	SetChromeHidden(chromeHidden);
	SetFrameless(loadFrameless);
	if (obs_data_get_bool(data, "visible"))
		show();
}

void DockWindow::Serialize(obs_data_t *data) const
{
	obs_data_set_string(data, "id", id.toUtf8().constData());
	obs_data_set_string(data, "name", Name().toUtf8().constData());
	obs_data_set_bool(data, "visible", isVisible());
	obs_data_set_bool(data, "locked", locked);
	obs_data_set_bool(data, "always_on_top", alwaysOnTop);
	obs_data_set_bool(data, "hide_chrome", chromeHidden);
	obs_data_set_bool(data, "frameless", frameless);
	obs_data_set_string(data, "geometry", saveGeometry().toBase64().constData());
	obs_data_set_string(data, "state", saveState().toBase64().constData());

	OBSDataArrayAutoRelease array = obs_data_array_create();
	for (BaseDock *dock : docks) {
		OBSDataAutoRelease item = obs_data_create();
		OBSDataAutoRelease params = obs_data_create();
		dock->SaveParams(params);
		obs_data_set_string(item, "id", dock->Id().toUtf8().constData());
		obs_data_set_string(item, "kind", dock->Kind().toUtf8().constData());
		obs_data_set_string(item, "title", dock->windowTitle().toUtf8().constData());
		obs_data_set_obj(item, "params", params);
		obs_data_array_push_back(array, item);
	}
	obs_data_set_array(data, "docks", array);
}

void DockWindow::Shutdown()
{
	if (shutdown)
		return;
	shutdown = true;
	if (frameless)
		qApp->removeEventFilter(this);
	for (BaseDock *dock : docks)
		dock->Shutdown();
}
