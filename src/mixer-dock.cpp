#include "mixer-dock.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

static constexpr float METER_MIN_DB = -60.0f;
static constexpr float METER_DECAY_DB = 1.5f; /* per tick (~33 ms) */

/* ------------------------------------------------------------------------ */
/* MeterWidget                                                                */

MeterWidget::MeterWidget(QWidget *parent) : QWidget(parent)
{
	std::fill(std::begin(levels), std::end(levels), METER_MIN_DB);
	std::fill(std::begin(holds), std::end(holds), METER_MIN_DB);
	setMinimumHeight(8);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void MeterWidget::SetLevels(int channels_, const float *peakDb)
{
	channels = std::clamp(channels_, 1, MAX_AUDIO_CHANNELS);
	const int wantedHeight = std::max(channels * 4, 8);
	if (maximumHeight() != wantedHeight)
		setFixedHeight(wantedHeight);

	for (int i = 0; i < channels; i++) {
		float db = std::isfinite(peakDb[i]) ? std::max(peakDb[i], METER_MIN_DB) : METER_MIN_DB;
		/* fast attack, slow release */
		levels[i] = db > levels[i] ? db : std::max(db, levels[i] - METER_DECAY_DB);
		holds[i] = db > holds[i] ? db : std::max(METER_MIN_DB, holds[i] - METER_DECAY_DB / 6.0f);
	}
	update();
}

void MeterWidget::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	const int w = width();
	const int h = height();
	const double barH = double(h) / channels;

	auto pos = [w](float db) {
		return int(double(w) * (db - METER_MIN_DB) / -METER_MIN_DB);
	};
	const int yellowX = pos(-20.0f);
	const int redX = pos(-9.0f);

	p.fillRect(rect(), QColor(0x20, 0x20, 0x20));

	for (int i = 0; i < channels; i++) {
		int y = int(i * barH);
		int bh = std::max(int((i + 1) * barH) - y - 1, 1);
		int x = pos(levels[i]);

		p.fillRect(0, y, std::min(x, yellowX), bh, QColor(0x4c, 0xff, 0x4c));
		if (x > yellowX)
			p.fillRect(yellowX, y, std::min(x, redX) - yellowX, bh, QColor(0xff, 0xff, 0x4c));
		if (x > redX)
			p.fillRect(redX, y, x - redX, bh, QColor(0xff, 0x4c, 0x4c));

		int hx = std::min(pos(holds[i]), w - 1);
		if (holds[i] > METER_MIN_DB)
			p.fillRect(hx, y, 2, bh, holds[i] > -9.0f ? QColor(0xff, 0x4c, 0x4c) : QColor(0xe0, 0xe0, 0xe0));
	}
}

/* ------------------------------------------------------------------------ */
/* MixerChannel                                                               */

MixerChannel::MixerChannel(obs_source_t *source, QWidget *parent) : QWidget(parent)
{
	std::fill(std::begin(peakAcc), std::end(peakAcc), -INFINITY);
	weakSource = OBSGetWeakRef(source);

	nameLabel = new QLabel(this);
	nameLabel->setTextFormat(Qt::PlainText);
	dbLabel = new QLabel(this);
	dbLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	dbLabel->setMinimumWidth(dbLabel->fontMetrics().horizontalAdvance(QStringLiteral("-100.0 dB")));
	meter = new MeterWidget(this);
	muteButton = new QPushButton(this);
	muteButton->setCheckable(true);
	muteButton->setText(QStringLiteral("Mute"));
	muteButton->setToolTip(QStringLiteral("Mute / unmute"));
	slider = new QSlider(Qt::Horizontal, this);
	slider->setRange(0, 1000);

	auto *top = new QHBoxLayout;
	top->setContentsMargins(0, 0, 0, 0);
	top->addWidget(nameLabel, 1);
	top->addWidget(dbLabel);

	auto *bottom = new QHBoxLayout;
	bottom->setContentsMargins(0, 0, 0, 0);
	bottom->addWidget(slider, 1);
	bottom->addWidget(muteButton);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(2);
	layout->addLayout(top);
	layout->addWidget(meter);
	layout->addLayout(bottom);

	fader = obs_fader_create(OBS_FADER_LOG);
	obs_fader_attach_source(fader, source);
	volmeter = obs_volmeter_create(OBS_FADER_LOG);
	obs_volmeter_attach_source(volmeter, source);
	obs_volmeter_add_callback(volmeter, VolmeterCallback, this);

	connect(slider, &QSlider::valueChanged, this, [this](int value) {
		obs_fader_set_deflection(fader, float(value) / 1000.0f);
	});
	connect(muteButton, &QPushButton::toggled, this, [this](bool muted) {
		OBSSourceAutoRelease src = obs_weak_source_get_source(weakSource);
		if (src && obs_source_muted(src) != muted)
			obs_source_set_muted(src, muted);
	});

	SyncName();
	Tick();
}

MixerChannel::~MixerChannel()
{
	obs_volmeter_remove_callback(volmeter, VolmeterCallback, this);
	obs_volmeter_detach_source(volmeter);
	obs_volmeter_destroy(volmeter);
	obs_fader_detach_source(fader);
	obs_fader_destroy(fader);
}

void MixerChannel::VolmeterCallback(void *param, const float[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
				    const float[MAX_AUDIO_CHANNELS])
{
	/* audio thread: keep the max since the last UI tick */
	auto *self = static_cast<MixerChannel *>(param);
	std::lock_guard<std::mutex> lock(self->peakMutex);
	for (int i = 0; i < MAX_AUDIO_CHANNELS; i++)
		self->peakAcc[i] = std::max(self->peakAcc[i], peak[i]);
	self->peakUpdated = true;
}

void MixerChannel::SyncName()
{
	OBSSourceAutoRelease src = obs_weak_source_get_source(weakSource);
	if (!src)
		return;
	QString name = QString::fromUtf8(obs_source_get_name(src));
	if (nameLabel->text() != name)
		nameLabel->setText(name);
}

void MixerChannel::Tick()
{
	float peaks[MAX_AUDIO_CHANNELS];
	{
		std::lock_guard<std::mutex> lock(peakMutex);
		std::copy(std::begin(peakAcc), std::end(peakAcc), peaks);
		if (peakUpdated)
			std::fill(std::begin(peakAcc), std::end(peakAcc), -INFINITY);
		else
			std::fill(std::begin(peaks), std::end(peaks), -INFINITY);
		peakUpdated = false;
	}
	meter->SetLevels(obs_volmeter_get_nr_channels(volmeter), peaks);

	if (!slider->isSliderDown()) {
		int value = int(std::lround(obs_fader_get_deflection(fader) * 1000.0f));
		if (slider->value() != value) {
			QSignalBlocker block(slider);
			slider->setValue(value);
		}
	}

	float db = obs_fader_get_db(fader);
	dbLabel->setText(db <= -96.0f || !std::isfinite(db) ? QStringLiteral("-inf dB")
							     : QString::number(db, 'f', 1) + QStringLiteral(" dB"));

	OBSSourceAutoRelease src = obs_weak_source_get_source(weakSource);
	if (src) {
		bool muted = obs_source_muted(src);
		if (muteButton->isChecked() != muted) {
			QSignalBlocker block(muteButton);
			muteButton->setChecked(muted);
		}
	}
}

/* ------------------------------------------------------------------------ */
/* MixerDock                                                                  */

MixerDock::MixerDock(const QString &id, const QString &title, QWidget *parent)
	: BaseDock(QStringLiteral("mixer"), id, title, parent)
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	container = new QWidget(scroll);
	list = new QVBoxLayout(container);
	list->setContentsMargins(2, 2, 2, 2);
	list->setSpacing(4);
	list->addStretch(1);
	scroll->setWidget(container);
	setWidget(scroll);

	timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, [this]() {
		if (ticks++ % 30 == 0)
			RefreshSources();
		for (MixerChannel *channel : channels)
			channel->Tick();
	});
	timer->start(33);
	RefreshSources();
}

struct AudioSourceEntry {
	QString uuid;
	QString name;
	int order; /* global audio channels first, in channel order */
	OBSSource source;
};

static bool IsMixerSource(obs_source_t *source)
{
	if (!(obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO))
		return false;
	if (!obs_source_active(source) || !obs_source_audio_active(source))
		return false;
	OBSDataAutoRelease priv = obs_source_get_private_settings(source);
	return !obs_data_get_bool(priv, "mixer_hidden");
}

void MixerDock::RefreshSources()
{
	std::vector<AudioSourceEntry> wanted;

	for (uint32_t ch = 0; ch < MAX_CHANNELS; ch++) {
		OBSSourceAutoRelease source = obs_get_output_source(ch);
		if (source && IsMixerSource(source))
			wanted.push_back({QString::fromUtf8(obs_source_get_uuid(source)),
					  QString::fromUtf8(obs_source_get_name(source)), int(ch), OBSSource(source)});
	}

	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto *out = static_cast<std::vector<AudioSourceEntry> *>(param);
			if (!IsMixerSource(source))
				return true;
			QString uuid = QString::fromUtf8(obs_source_get_uuid(source));
			for (auto &e : *out)
				if (e.uuid == uuid)
					return true;
			out->push_back({uuid, QString::fromUtf8(obs_source_get_name(source)), MAX_CHANNELS,
					OBSSource(source)});
			return true;
		},
		&wanted);

	std::stable_sort(wanted.begin(), wanted.end(), [](const AudioSourceEntry &a, const AudioSourceEntry &b) {
		if (a.order != b.order)
			return a.order < b.order;
		return a.name.localeAwareCompare(b.name) < 0;
	});

	/* remove channels that are gone */
	QStringList keep;
	for (auto &e : wanted)
		keep << e.uuid;
	for (auto it = channels.begin(); it != channels.end();) {
		if (!keep.contains(it.key())) {
			delete it.value();
			it = channels.erase(it);
		} else {
			++it;
		}
	}

	/* add new ones and reorder */
	int index = 0;
	for (auto &e : wanted) {
		MixerChannel *channel = channels.value(e.uuid, nullptr);
		if (!channel) {
			channel = new MixerChannel(e.source, container);
			channels.insert(e.uuid, channel);
		} else {
			channel->SyncName();
		}
		if (list->indexOf(channel) != index) {
			list->removeWidget(channel);
			list->insertWidget(index, channel);
		}
		index++;
	}
}

void MixerDock::Shutdown()
{
	timer->stop();
	qDeleteAll(channels);
	channels.clear();
}
