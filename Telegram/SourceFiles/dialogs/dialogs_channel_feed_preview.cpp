#include "dialogs/dialogs_channel_feed_preview.h"

#include "core/application.h"
#include "core/enhanced_settings.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "webview/webview_data_stream_memory.h"
#include "webview/webview_embed.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"

#include <QtCore/QTemporaryDir>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

namespace ChannelFeedUi {
namespace {

QString PublicUrl(const QString &username, int message) {
	return message
		? u"https://t.me/%1/%2?embed=1&mode=tme"_q.arg(username).arg(message)
		: u"https://t.me/s/"_q + username;
}

QByteArray PageHtml(const Api::FeedAddress &address, int page) {
	const auto range = Api::FeedPageAround(address.message, page);
	auto html = QByteArray(R"HTML(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>body{margin:0}iframe{display:block;width:100%;border:none;height:50vh}</style>
<script>
addEventListener('message', event => {
  if (event.origin !== 'https://t.me') return;
  const frame = Array.from(document.querySelectorAll('iframe'))
    .find(f => f.contentWindow === event.source);
  if (!frame) return;
  let data = event.data;
  if (typeof data === 'string') {
    try { data = JSON.parse(data); } catch { return; }
  }
  if (data && data.event === 'resize' && Number(data.height) > 0) {
    frame.style.height = Math.min(Number(data.height), 10000) + 'px';
  }
});
</script>)HTML");
	for (auto id = range.first; id <= range.last; ++id) {
		html += "<iframe sandbox=\"allow-scripts allow-same-origin allow-presentation\" "
			"allowfullscreen loading=\"lazy\" src=\"";
		html += PublicUrl(address.username, id).toHtmlEscaped().toUtf8();
		html += (id == address.message) ? "\" id=\"target\"></iframe>" : "\"></iframe>";
	}
	html += "<script>document.getElementById('target')?.scrollIntoView()</script>";
	return html;
}

class WebPreview final : public Ui::RpWidget {
public:
	WebPreview(QWidget *parent, Api::FeedAddress address);
	~WebPreview();

	void start();
	void stop();
	void changePage(int delta);
	void setControls(
		QPointer<Ui::RoundButton> previous,
		QPointer<Ui::RoundButton> next);

private:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	int resizeGetHeight(int width) override;
	void open();
	void navigate();
	void fail(QString text);

	const Api::FeedAddress _address;
	QNetworkAccessManager _network;
	QPointer<QNetworkReply> _reply;
	QPointer<Ui::RoundButton> _previous;
	QPointer<Ui::RoundButton> _next;
	std::unique_ptr<QTemporaryDir> _storage;
	std::string _profileId;
	std::unique_ptr<Webview::Window> _view;
	QString _status;
	QString _resource;
	int _page = 0;
	uint64 _generation = 0;

};

WebPreview::WebPreview(QWidget *parent, Api::FeedAddress address)
: RpWidget(parent)
, _address(std::move(address))
, _status(tr::lng_contacts_loading(tr::now)) {
}

WebPreview::~WebPreview() {
	stop();
}

void WebPreview::setControls(
		QPointer<Ui::RoundButton> previous,
		QPointer<Ui::RoundButton> next) {
	_previous = previous;
	_next = next;
	_previous->setDisabled(true);
	_next->setDisabled(true);
}

void WebPreview::start() {
	auto request = QNetworkRequest(QUrl(PublicUrl(_address.username, _address.message)));
	request.setTransferTimeout(15000);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::ManualRedirectPolicy);
	const auto reply = _network.get(request);
	_reply = reply;
	QObject::connect(reply, &QNetworkReply::readyRead, this, [=] {
		if (reply->bytesAvailable() > 1024 * 1024) {
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (_reply != reply) {
			return;
		}
		_reply = nullptr;
		const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (code == 429) {
			fail(tr::lng_channel_feed_web_limit(tr::now));
			return;
		} else if (!code || code >= 500
			|| (code == 200 && reply->error() != QNetworkReply::NoError)) {
			fail(tr::lng_channel_feed_failed(tr::now));
			return;
		}
		const auto html = reply->readAll();
		auto marker = QByteArray("data-post=\"") + _address.username.toLower().toUtf8() + '/';
		if (_address.message) {
			marker += QByteArray::number(_address.message) + '"';
		}
		if (code != 200 || !html.toLower().contains(marker)
			|| (_address.message && html.contains("tgme_widget_message_error"))) {
			fail(_address.message
				? tr::lng_channel_feed_web_empty(tr::now)
				: tr::lng_channel_feed_web_link(tr::now));
			return;
		}
		open();
	});
}

void WebPreview::open() {
	_storage = std::make_unique<QTemporaryDir>();
	if (!_storage->isValid()) {
		fail(tr::lng_channel_feed_web_error(tr::now));
		return;
	}
	_profileId = Webview::GenerateStorageToken();
	_view = std::make_unique<Webview::Window>(this, Webview::WindowConfig{
		.opaqueBg = st::windowBg->c,
		.storageId = { _storage->path(), QByteArray::fromStdString(_profileId) },
		.safe = true,
	});
	const auto widget = _view->widget();
	if (!widget) {
		fail(tr::lng_channel_feed_web_error(tr::now));
		return;
	}
	_view->setNavigationPolicyHandler([=](const QString &url, bool newWindow) {
		if (newWindow) {
			return false;
		} else if (!_address.message) {
			return url == PublicUrl(_address.username, 0);
		}
#if defined Q_OS_WIN
		return url == u"http://desktop-app-resource/"_q + _resource;
#else
		return !_resource.isEmpty() && url.endsWith(u"/"_q + _resource);
#endif
	});
	_view->setDataRequestHandler([=](Webview::DataRequest request) {
		auto id = QString::fromStdString(request.id);
		if (id.startsWith('/')) {
			id.remove(0, 1);
		}
		if (!_address.message || id != _resource) {
			return Webview::DataResult::Failed;
		}
		request.done({
			.stream = std::make_unique<Webview::DataStreamFromMemory>(
				PageHtml(_address, _page),
				"text/html; charset=utf-8"),
		});
		return Webview::DataResult::Done;
	});
	QObject::connect(widget, &QObject::destroyed, this, [=] {
		crl::on_main(this, [=] {
			if (_view && !_view->widget()) {
				fail(tr::lng_channel_feed_web_error(tr::now));
			}
		});
	});
	widget->setGeometry(rect());
	widget->show();
	navigate();
}

void WebPreview::changePage(int delta) {
	if (!_view || !_view->widget()) {
		return;
	}
	const auto range = Api::FeedPageAround(_address.message, _page + delta);
	if (range.first) {
		_page += delta;
		navigate();
	}
}

void WebPreview::navigate() {
	const auto generation = ++_generation;
	_view->setNavigationDoneHandler([=](bool success) {
		crl::on_main(this, [=] {
			if (generation != _generation || !_view) {
				return;
			} else if (!success) {
				fail(tr::lng_channel_feed_web_error(tr::now));
			} else if (_previous && _next) {
				const auto range = Api::FeedPageAround(_address.message, _page);
				_previous->setDisabled(!range.previous);
				_next->setDisabled(!range.next);
			}
		});
	});
	if (_address.message) {
		_previous->setDisabled(true);
		_next->setDisabled(true);
		_resource = u"html/preview-"_q + QString::number(generation);
		_view->navigateToData(_resource);
	} else {
		_view->navigate(PublicUrl(_address.username, 0));
	}
}

void WebPreview::fail(QString text) {
	stop();
	_status = std::move(text);
	update();
}

void WebPreview::stop() {
	++_generation;
	if (const auto reply = _reply.data()) {
		_reply = nullptr;
		reply->abort();
	}
	_view = nullptr;
	if (!_profileId.empty()) {
		Webview::ClearStorageDataByToken(base::take(_profileId));
	}
	if (_storage && _storage->isValid()
		&& Webview::DeferTemporaryStorageRemoval(_storage->path())) {
		_storage->setAutoRemove(false);
	}
	_storage = nullptr;
}

void WebPreview::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::windowBg);
	p.setFont(st::normalFont);
	p.setPen(st::windowFg);
	p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, _status);
}

void WebPreview::resizeEvent(QResizeEvent *e) {
	if (_view && _view->widget()) {
		_view->widget()->setGeometry(rect());
	}
}

int WebPreview::resizeGetHeight(int width) {
	return st::channelFeedWebSize.height();
}

}

void ShowWebPreview(
		not_null<Window::SessionController*> controller,
		Api::FeedAddress address) {
	if (!EnhancedSettings::ChannelFeedEnabled() || address.username.isEmpty()
		|| Core::App().passcodeLocked() || Core::App().screenIsLocked()) {
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_channel_feed_web());
		box->setWidth(st::channelFeedWebSize.width());
		const auto preview = box->addRow(object_ptr<WebPreview>(
			box->verticalLayout(),
			address), style::margins());
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });
		if (address.message) {
			preview->setControls(
				box->addLeftButton(tr::lng_channel_feed_previous(), [=] {
					preview->changePage(-1);
				}),
				box->addButton(tr::lng_channel_feed_next(), [=] {
					preview->changePage(1);
				}));
		}
		box->boxClosing() | rpl::on_next([=] {
			preview->stop();
		}, box->lifetime());
		preview->start();
		EnhancedSettings::ChannelFeedChanges() | rpl::on_next([=] {
			box->closeBox();
		}, box->lifetime());
		rpl::merge(
			Core::App().passcodeLockChanges(),
			Core::App().screenIsLockedValue()
		) | rpl::on_next([=](bool locked) {
			if (locked) {
				box->closeBox();
			}
		}, box->lifetime());
		controller->window().sessionControllerValue() | rpl::on_next([=](
				Window::SessionController *current) {
			if (current != controller.get()) {
				box->closeBox();
			}
		}, box->lifetime());
	}));
}

}
