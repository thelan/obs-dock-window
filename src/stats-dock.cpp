#include "stats-dock.hpp"

#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <cstring>

#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

static QString FormatBytes(uint64_t bytes)
{
	const char *units[] = {"MB", "GB", "TB"};
	double num = double(bytes) / (1024.0 * 1024.0);
	int unit = 0;
	while (num >= 1024.0 && unit < 2) {
		num /= 1024.0;
		unit++;
	}
	return QString::number(num, 'f', 1) + QStringLiteral(" ") + QString::fromLatin1(units[unit]);
}

static QString FormatFrames(uint32_t part, uint32_t total)
{
	double pct = total ? double(part) / double(total) * 100.0 : 0.0;
	return QStringLiteral("%1 / %2 (%3%)").arg(part).arg(total).arg(pct, 0, 'f', 1);
}

/* same logic as OBSBasic::GetCurrentOutputPath() */
static const char *CurrentOutputPath()
{
	config_t *config = obs_frontend_get_profile_config();
	if (!config)
		return nullptr;
	const char *mode = config_get_string(config, "Output", "Mode");
	if (mode && strcmp(mode, "Advanced") == 0) {
		const char *recType = config_get_string(config, "AdvOut", "RecType");
		if (recType && strcmp(recType, "FFmpeg") == 0)
			return config_get_string(config, "AdvOut", "FFFilePath");
		return config_get_string(config, "AdvOut", "RecFilePath");
	}
	return config_get_string(config, "SimpleOutput", "FilePath");
}

StatsDock::StatsDock(const QString &id, const QString &title, QWidget *parent)
	: BaseDock(QStringLiteral("stats"), id, title, parent)
{
	auto *content = new QWidget(this);
	auto *form = new QFormLayout;
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setLabelAlignment(Qt::AlignRight);

	auto row = [form, content](const QString &label) {
		auto *value = new QLabel(content);
		value->setTextInteractionFlags(Qt::TextSelectableByMouse);
		form->addRow(label, value);
		return value;
	};

	fps = row(QStringLiteral("FPS"));
	cpu = row(QStringLiteral("CPU usage"));
	memory = row(QStringLiteral("Memory usage"));
	disk = row(QStringLiteral("Disk space available"));
	renderTime = row(QStringLiteral("Average render time"));
	renderLag = row(QStringLiteral("Missed frames (rendering lag)"));
	encodeLag = row(QStringLiteral("Skipped frames (encoding lag)"));
	stream.status = row(QStringLiteral("Stream"));
	stream.dropped = row(QStringLiteral("Stream dropped frames"));
	stream.bitrate = row(QStringLiteral("Stream bitrate"));
	record.status = row(QStringLiteral("Recording"));
	record.bitrate = row(QStringLiteral("Recording bitrate"));

	auto *reset = new QPushButton(QStringLiteral("Reset"), content);
	connect(reset, &QPushButton::clicked, this, &StatsDock::Reset);

	auto *layout = new QVBoxLayout(content);
	layout->addLayout(form);
	layout->addWidget(reset, 0, Qt::AlignRight);
	layout->addStretch(1);
	setWidget(content);

	cpuInfo = os_cpu_usage_info_start();
	Reset();

	timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, &StatsDock::Update);
	timer->start(1000);
	Update();
}

StatsDock::~StatsDock()
{
	Shutdown();
}

void StatsDock::Shutdown()
{
	if (timer)
		timer->stop();
	if (cpuInfo) {
		os_cpu_usage_info_destroy(cpuInfo);
		cpuInfo = nullptr;
	}
}

void StatsDock::Reset()
{
	video_t *video = obs_get_video();
	firstEncoded = video ? video_output_get_total_frames(video) : 0;
	firstSkipped = video ? video_output_get_skipped_frames(video) : 0;
	firstRendered = obs_get_total_frames();
	firstLagged = obs_get_lagged_frames();
	Update();
}

void StatsDock::Update()
{
	fps->setText(QString::number(obs_get_active_fps(), 'f', 2));

	if (cpuInfo)
		cpu->setText(QString::number(os_cpu_usage_info_query(cpuInfo), 'f', 1) + QStringLiteral("%"));

	memory->setText(FormatBytes(os_get_proc_resident_size()));

	const char *path = CurrentOutputPath();
	disk->setText(path && *path ? FormatBytes(os_get_free_disk_space(path)) : QStringLiteral("-"));

	renderTime->setText(QString::number(double(obs_get_average_frame_time_ns()) / 1000000.0, 'f', 1) +
			    QStringLiteral(" ms"));

	uint32_t rendered = obs_get_total_frames() - firstRendered;
	uint32_t lagged = obs_get_lagged_frames() - firstLagged;
	renderLag->setText(FormatFrames(lagged, rendered));

	video_t *video = obs_get_video();
	if (video) {
		uint32_t encoded = video_output_get_total_frames(video) - firstEncoded;
		uint32_t skipped = video_output_get_skipped_frames(video) - firstSkipped;
		encodeLag->setText(FormatFrames(skipped, encoded));
	}

	OBSOutputAutoRelease streamOut = obs_frontend_get_streaming_output();
	UpdateOutput(streamOut, stream, obs_frontend_streaming_active());
	OBSOutputAutoRelease recordOut = obs_frontend_get_recording_output();
	UpdateOutput(recordOut, record, obs_frontend_recording_active());
}

void StatsDock::UpdateOutput(obs_output_t *output, OutputStats &stats, bool active)
{
	if (!output || !active) {
		stats.status->setText(QStringLiteral("Inactive"));
		if (stats.dropped)
			stats.dropped->setText(QStringLiteral("-"));
		stats.bitrate->setText(QStringLiteral("-"));
		stats.lastBytes = 0;
		stats.lastTime = 0;
		return;
	}

	bool reconnecting = obs_output_reconnecting(output);
	stats.status->setText(reconnecting ? QStringLiteral("Reconnecting") : QStringLiteral("Live"));
	stats.status->setStyleSheet(reconnecting ? QStringLiteral("color: #ff4c4c") : QStringLiteral("color: #4cff4c"));

	if (stats.dropped) {
		int total = obs_output_get_total_frames(output);
		int dropped = obs_output_get_frames_dropped(output);
		stats.dropped->setText(FormatFrames(uint32_t(std::max(dropped, 0)), uint32_t(std::max(total, 0))));
	}

	uint64_t bytes = obs_output_get_total_bytes(output);
	uint64_t now = os_gettime_ns();
	if (stats.lastTime && now > stats.lastTime && bytes >= stats.lastBytes) {
		double seconds = double(now - stats.lastTime) / 1000000000.0;
		double kbps = double(bytes - stats.lastBytes) * 8.0 / 1000.0 / seconds;
		stats.bitrate->setText(QString::number(kbps, 'f', 0) + QStringLiteral(" kb/s"));
	}
	stats.lastBytes = bytes;
	stats.lastTime = now;
}
