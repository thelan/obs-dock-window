#include "canvas-dock.hpp"

#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <algorithm>

#include <QEvent>
#include <QPlatformSurfaceEvent>
#include <QTimer>
#include <QWindow>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <obs-nix-platform.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

/* ------------------------------------------------------------------------ */
/* Studio mode preview scene                                                  */

static std::mutex previewMutex;
static OBSWeakSource previewScene;

void CanvasUpdatePreviewScene()
{
	OBSWeakSource weak;
	if (obs_frontend_preview_program_mode_active()) {
		OBSSourceAutoRelease scene = obs_frontend_get_current_preview_scene();
		if (scene)
			weak = OBSGetWeakRef(scene);
	}

	std::lock_guard<std::mutex> lock(previewMutex);
	previewScene = weak;
}

void CanvasClearPreviewScene()
{
	std::lock_guard<std::mutex> lock(previewMutex);
	previewScene = nullptr;
}

static obs_source_t *GetPreviewSceneRef()
{
	std::lock_guard<std::mutex> lock(previewMutex);
	return previewScene ? obs_weak_source_get_source(previewScene) : nullptr;
}

/* ------------------------------------------------------------------------ */
/* CanvasDisplay                                                              */

static bool WindowToGS(QWindow *window, gs_window &gswindow)
{
#ifdef _WIN32
	gswindow.hwnd = (HWND)window->winId();
	return true;
#elif defined(__APPLE__)
	gswindow.view = (id)window->winId();
	return true;
#else
	switch (obs_get_nix_platform()) {
	case OBS_NIX_PLATFORM_X11_EGL:
		gswindow.id = window->winId();
		gswindow.display = obs_get_nix_platform_display();
		return true;
#ifdef ENABLE_WAYLAND
	case OBS_NIX_PLATFORM_WAYLAND:
		gswindow.display = (void *)window->winId();
		return gswindow.display != nullptr;
#endif
	default:
		return false;
	}
#endif
}

CanvasDisplay::CanvasDisplay(CanvasTarget target_, QWidget *parent) : QWidget(parent), target(target_)
{
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_NativeWindow);
	setMinimumSize(64, 36);
	WatchWindowHandle();
}

CanvasDisplay::~CanvasDisplay()
{
	destroying = true;
	DestroyDisplay();
	SetSource(nullptr);
}

void CanvasDisplay::SetSource(obs_source_t *source)
{
	OBSSourceAutoRelease old;
	{
		std::lock_guard<std::mutex> lock(sourceMutex);
		if (showing && weakSource)
			old = obs_weak_source_get_source(weakSource);
		weakSource = source ? OBSGetWeakRef(source) : OBSWeakSource();
		showing = false;
		if (source) {
			obs_source_inc_showing(source);
			showing = true;
		}
	}
	if (old)
		obs_source_dec_showing(old);
}

void CanvasDisplay::SetCanvas(obs_canvas_t *canvas)
{
	std::lock_guard<std::mutex> lock(sourceMutex);
	weakCanvas = canvas ? OBSGetWeakRef(canvas) : OBSWeakCanvas();
}

bool CanvasDisplay::HasCanvas()
{
	std::lock_guard<std::mutex> lock(sourceMutex);
	if (!weakCanvas)
		return false;
	OBSCanvasAutoRelease canvas = obs_weak_canvas_get_canvas(weakCanvas);
	return canvas && !obs_canvas_removed(canvas);
}

bool CanvasDisplay::HasSource()
{
	std::lock_guard<std::mutex> lock(sourceMutex);
	if (!weakSource)
		return false;
	return !obs_weak_source_expired(weakSource);
}

void CanvasDisplay::WatchWindowHandle()
{
	QWindow *handle = windowHandle();
	if (!handle || handle == watchedHandle)
		return;
	handle->installEventFilter(this);
	watchedHandle = handle;
	connect(handle, &QObject::destroyed, this, [this, handle]() {
		if (watchedHandle == handle)
			watchedHandle = nullptr;
	});
}

void CanvasDisplay::CreateDisplay()
{
	if (display || destroying)
		return;

	WatchWindowHandle();
	QWindow *handle = windowHandle();
	if (!handle || !handle->isExposed())
		return;

	QSize size = this->size() * devicePixelRatioF();

	gs_init_data info = {};
	info.cx = std::max(size.width(), 1);
	info.cy = std::max(size.height(), 1);
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;

	if (!WindowToGS(handle, info.window))
		return;

	display = obs_display_create(&info, 0x000000);
	if (!display) {
		obs_log(LOG_WARNING, "failed to create display for canvas dock");
		return;
	}
	obs_display_add_draw_callback(display, Render, this);
}

void CanvasDisplay::DestroyDisplay()
{
	if (!display)
		return;
	obs_display_remove_draw_callback(display, Render, this);
	obs_display_destroy(display);
	display = nullptr;
}

void CanvasDisplay::ResizeDisplay()
{
	if (!display)
		return;
	QSize size = this->size() * devicePixelRatioF();
	obs_display_resize(display, std::max(size.width(), 1), std::max(size.height(), 1));
}

bool CanvasDisplay::event(QEvent *event)
{
	switch (event->type()) {
	case QEvent::WinIdChange:
		/* native surface replaced (dock floated / re-docked) */
		DestroyDisplay();
		WatchWindowHandle();
		QTimer::singleShot(0, this, [this]() {
			CreateDisplay();
			ResizeDisplay();
		});
		break;
	default:
		break;
	}
	return QWidget::event(event);
}

bool CanvasDisplay::eventFilter(QObject *obj, QEvent *event)
{
	if (obj == watchedHandle) {
		if (event->type() == QEvent::PlatformSurface) {
			auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
			if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
				DestroyDisplay();
		} else if (event->type() == QEvent::Expose) {
			CreateDisplay();
			ResizeDisplay();
		}
	}
	return QWidget::eventFilter(obj, event);
}

void CanvasDisplay::paintEvent(QPaintEvent *event)
{
	CreateDisplay();
	QWidget::paintEvent(event);
}

void CanvasDisplay::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	CreateDisplay();
	ResizeDisplay();
}

void CanvasDisplay::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	CreateDisplay();
	if (display)
		obs_display_set_enabled(display, true);
}

void CanvasDisplay::hideEvent(QHideEvent *event)
{
	/* stop rendering while the dock is closed / tab not visible */
	if (display)
		obs_display_set_enabled(display, false);
	QWidget::hideEvent(event);
}

void CanvasDisplay::Render(void *data, uint32_t cx, uint32_t cy)
{
	auto *self = static_cast<CanvasDisplay *>(data);
	OBSSourceAutoRelease source;
	OBSCanvasAutoRelease canvas;

	switch (self->target) {
	case CanvasTarget::Program:
		break;
	case CanvasTarget::Preview:
		source = GetPreviewSceneRef(); /* null when studio mode is off */
		break;
	case CanvasTarget::Source: {
		std::lock_guard<std::mutex> lock(self->sourceMutex);
		if (self->weakSource)
			source = obs_weak_source_get_source(self->weakSource);
		if (!source)
			return;
		break;
	}
	case CanvasTarget::Canvas: {
		std::lock_guard<std::mutex> lock(self->sourceMutex);
		if (self->weakCanvas)
			canvas = obs_weak_canvas_get_canvas(self->weakCanvas);
		if (!canvas || obs_canvas_removed(canvas))
			return;
		break;
	}
	}

	uint32_t baseCX, baseCY;
	if (source) {
		baseCX = std::max(obs_source_get_width(source), 1u);
		baseCY = std::max(obs_source_get_height(source), 1u);
	} else if (canvas) {
		obs_video_info ovi;
		if (!obs_canvas_get_video_info(canvas, &ovi))
			return;
		baseCX = std::max(ovi.base_width, 1u);
		baseCY = std::max(ovi.base_height, 1u);
	} else {
		obs_video_info ovi;
		if (!obs_get_video_info(&ovi))
			return;
		baseCX = std::max(ovi.base_width, 1u);
		baseCY = std::max(ovi.base_height, 1u);
	}

	/* fit and center, keeping aspect ratio */
	double windowAspect = double(cx) / double(std::max(cy, 1u));
	double baseAspect = double(baseCX) / double(baseCY);
	int newCX, newCY;
	if (windowAspect > baseAspect) {
		newCY = int(cy);
		newCX = int(double(cy) * baseAspect);
	} else {
		newCX = int(cx);
		newCY = int(double(cx) / baseAspect);
	}
	int x = int(cx) / 2 - newCX / 2;
	int y = int(cy) / 2 - newCY / 2;

	gs_viewport_push();
	gs_projection_push();
	gs_ortho(0.0f, float(baseCX), 0.0f, float(baseCY), -100.0f, 100.0f);
	gs_set_viewport(x, y, newCX, newCY);

	if (source)
		obs_source_video_render(source);
	else if (canvas)
		obs_canvas_render(canvas); /* same as Aitum Vertical projectors */
	else
		obs_render_main_texture();

	gs_projection_pop();
	gs_viewport_pop();
}

/* ------------------------------------------------------------------------ */
/* CanvasDock                                                                 */

CanvasDock::CanvasDock(const QString &id, const QString &title, CanvasTarget target_, const QString &sourceUuid_,
		       const QString &sourceName_, QWidget *parent)
	: BaseDock(QStringLiteral("canvas"), id, title, parent),
	  target(target_),
	  sourceUuid(sourceUuid_),
	  sourceName(sourceName_)
{
	display = new CanvasDisplay(target, this);
	setWidget(display);

	if (target == CanvasTarget::Source || target == CanvasTarget::Canvas) {
		target == CanvasTarget::Source ? ResolveSource() : ResolveCanvas();
		/* sources/canvases can be removed or the scene collection
		 * switched: look them up again when they are gone */
		resolveTimer = new QTimer(this);
		connect(resolveTimer, &QTimer::timeout, this, [this]() {
			if (target == CanvasTarget::Source && !display->HasSource())
				ResolveSource();
			else if (target == CanvasTarget::Canvas && !display->HasCanvas())
				ResolveCanvas();
		});
		resolveTimer->start(2000);
	}
}

void CanvasDock::ResolveSource()
{
	OBSSourceAutoRelease source;
	if (!sourceUuid.isEmpty())
		source = obs_get_source_by_uuid(sourceUuid.toUtf8().constData());
	if (!source && !sourceName.isEmpty()) {
		source = obs_get_source_by_name(sourceName.toUtf8().constData());
		if (source)
			sourceUuid = QString::fromUtf8(obs_source_get_uuid(source));
	}
	if (source)
		sourceName = QString::fromUtf8(obs_source_get_name(source));
	display->SetSource(source);
}

void CanvasDock::ResolveCanvas()
{
	OBSCanvasAutoRelease canvas;
	if (!sourceUuid.isEmpty())
		canvas = obs_get_canvas_by_uuid(sourceUuid.toUtf8().constData());
	if (!canvas && !sourceName.isEmpty()) {
		canvas = obs_get_canvas_by_name(sourceName.toUtf8().constData());
		if (canvas)
			sourceUuid = QString::fromUtf8(obs_canvas_get_uuid(canvas));
	}
	if (canvas)
		sourceName = QString::fromUtf8(obs_canvas_get_name(canvas));
	display->SetCanvas(canvas);
}

void CanvasDock::SaveParams(obs_data_t *params) const
{
	obs_data_set_string(params, "target", TargetToString(target));
	if (target == CanvasTarget::Source) {
		obs_data_set_string(params, "source_uuid", sourceUuid.toUtf8().constData());
		obs_data_set_string(params, "source_name", sourceName.toUtf8().constData());
	} else if (target == CanvasTarget::Canvas) {
		obs_data_set_string(params, "canvas_uuid", sourceUuid.toUtf8().constData());
		obs_data_set_string(params, "canvas_name", sourceName.toUtf8().constData());
	}
}

void CanvasDock::Shutdown()
{
	if (resolveTimer)
		resolveTimer->stop();
	display->DestroyDisplay();
	display->SetSource(nullptr);
	display->SetCanvas(nullptr);
}

const char *CanvasDock::TargetToString(CanvasTarget target)
{
	switch (target) {
	case CanvasTarget::Program:
		return "program";
	case CanvasTarget::Preview:
		return "preview";
	case CanvasTarget::Source:
		return "source";
	case CanvasTarget::Canvas:
		return "canvas";
	}
	return "program";
}

CanvasTarget CanvasDock::TargetFromString(const char *str)
{
	if (str && strcmp(str, "preview") == 0)
		return CanvasTarget::Preview;
	if (str && strcmp(str, "source") == 0)
		return CanvasTarget::Source;
	if (str && strcmp(str, "canvas") == 0)
		return CanvasTarget::Canvas;
	return CanvasTarget::Program;
}
