/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_merge_album_helpers.h"
#include <algorithm>
#include "base/integration.h"
#include "tests/test_named_checks.hpp"
#include "ui/effects/animations.h"
#include "ui/style/style_core.h"
#include "ui/style/style_core_font.h"
#include "ui/style/style_core_scale.h"
#include "ui/text/text.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/emoji_config.h"
#include "ui/integration.h"
#include "ui/qt_object_factory.h"
#include "ui/rp_widget.h"

#include "styles/style_basic.h"
#include "styles/style_widgets.h"

#include <crl/crl_on_main.h>
#include <rpl/never.h>

#include <QtCore/QMimeData>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtGui/QClipboard>
#include <QtGui/QFontDatabase>
#include <QtGui/QFontInfo>
#include <QtGui/QImage>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QTextDocument>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>

#include <array>
#include <cstdio>
#include <vector>

namespace {

using Test::NamedChecks::Check;
using Test::NamedChecks::FirstFailure;

constexpr auto kParseFlags = TextParseLinks
	| TextParseMentions
	| TextParseHashtags
	| TextParseBotCommands;

constexpr auto kLineHeight = 18;
constexpr auto kOrigin = QPoint(4, 4);
constexpr auto kCanvas = QRect(0, 0, 200, 120);

struct SymbolHit {
	int symbol = 0;
	bool upon = false;
	bool after = false;

	friend inline bool operator==(
		const SymbolHit &,
		const SymbolHit &) = default;
};

using InputMethodAttributes = QList<QInputMethodEvent::Attribute>;

struct InputMethodRow {
	const char *name = nullptr;
	TextWithTags initial;
	int breakAt = -1;
	int maxLength = 0;
	int from = 3;
	int till = 3;
	QString preedit;
	QString commit;
	int replacementStart = 0;
	int replacementLength = 0;
	TextWithTags expected;
	std::optional<TextWithTags> undone;
	QString changes;
	bool splices = true;
	Fn<void(not_null<Ui::InputField*>)> setup;
	Fn<InputMethodAttributes(not_null<Ui::InputField*>)> attributes;
	bool typed = false;
	std::optional<TextWithTags> paste;
};

class BaseIntegration final : public base::Integration {
public:
	using Integration::Integration;

	void enterFromEventLoop(FnMut<void()> &&method) override;
	bool logSkipDebug() override;
	void logMessageDebug(const QString &message) override;
	void logMessage(const QString &message) override;

};

class UiIntegration final : public Ui::Integration {
public:
	void postponeCall(FnMut<void()> &&callable) override;
	void registerLeaveSubscription(not_null<QWidget*> widget) override;
	void unregisterLeaveSubscription(not_null<QWidget*> widget) override;
	[[nodiscard]] QString emojiCacheFolder() override;
	[[nodiscard]] QString fontsCacheFolder() override;
	[[nodiscard]] QString openglCheckFilePath() override;
	[[nodiscard]] QString angleBackendFilePath() override;
	void touchCounterIncrement() override;
	[[nodiscard]] int touchCounterNow() override;

};

class RejectedMime final : public QMimeData {
public:
	RejectedMime(not_null<Ui::InputField*> field, int position);

	bool hasFormat(const QString &mimeType) const override;

private:
	const not_null<Ui::InputField*> _field;
	const int _position = 0;

};

void BaseIntegration::enterFromEventLoop(FnMut<void()> &&method) {
	method();
}

bool BaseIntegration::logSkipDebug() {
	return true;
}

void BaseIntegration::logMessageDebug(const QString &message) {
}

void BaseIntegration::logMessage(const QString &message) {
}

void UiIntegration::postponeCall(FnMut<void()> &&callable) {
}

void UiIntegration::registerLeaveSubscription(not_null<QWidget*> widget) {
}

void UiIntegration::unregisterLeaveSubscription(not_null<QWidget*> widget) {
}

QString UiIntegration::emojiCacheFolder() {
	return QString();
}

QString UiIntegration::fontsCacheFolder() {
	return QString();
}

QString UiIntegration::openglCheckFilePath() {
	return QString();
}

QString UiIntegration::angleBackendFilePath() {
	return QString();
}

void UiIntegration::touchCounterIncrement() {
}

int UiIntegration::touchCounterNow() {
	return 0;
}

RejectedMime::RejectedMime(
	not_null<Ui::InputField*> field,
	int position)
: _field(field)
, _position(position) {
	setParent(field);
}

bool RejectedMime::hasFormat(const QString &mimeType) const {
	auto cursor = _field->textCursor();
	cursor.setPosition(_position);
	_field->setTextCursor(cursor);
	return false;
}

[[nodiscard]] QString StartOffscreenStyle() {
	const auto platform = QGuiApplication::platformName();
	if (platform != u"offscreen"_q) {
		return u"platform '%1', expected 'offscreen'"_q.arg(platform);
	}
	const auto screen = QGuiApplication::primaryScreen();
	if (!screen) {
		return u"no primary screen"_q;
	}
	const auto dpi = screen->logicalDotsPerInch();
	const auto ratio = screen->devicePixelRatio();
	if (dpi != 96. || ratio != 1.) {
		return u"screen %1 dpi at ratio %2, expected 96 dpi at ratio 1"_q
			.arg(dpi)
			.arg(ratio);
	}
	const auto before = QFontDatabase::families();
	if (!before.isEmpty()) {
		return u"families before registration: "_q + before.join(u", "_q);
	}
	style::SetDevicePixelRatio(1);
	style::internal::StartFonts();
	const auto after = QFontDatabase::families();
	const auto bundled = QSet<QString>{
		u"Open Sans"_q,
		u"Vazirmatn UI NL"_q,
	};
	if (QSet<QString>(after.begin(), after.end()) != bundled) {
		return u"families after registration: "_q + after.join(u", "_q);
	}
	style::StartManager(style::kScaleDefault);
	if (style::Scale() != style::kScaleDefault) {
		return u"style scale %1, expected %2"_q
			.arg(style::Scale())
			.arg(style::kScaleDefault);
	}
	const auto family = QFontInfo(st::defaultTextStyle.font->f).family();
	if (family != u"Open Sans"_q) {
		return u"default text style family '%1'"_q.arg(family);
	}
	return QString();
}

[[nodiscard]] QString Escaped(const QString &text) {
	auto result = QString();
	for (const auto ch : text) {
		const auto code = int(ch.unicode());
		if (code >= 0x20 && code < 0x7F) {
			result.append(ch);
		} else {
			result.append(u"\\u%1"_q.arg(code, 4, 16, QChar('0')));
		}
	}
	return result;
}

[[nodiscard]] QString Describe(const TextWithEntities &value) {
	auto result = u"'%1'"_q.arg(Escaped(value.text));
	for (const auto &entity : value.entities) {
		result += u" (%1,%2,%3)"_q
			.arg(int(entity.type()))
			.arg(entity.offset())
			.arg(entity.length());
	}
	return result;
}

[[nodiscard]] QString ExpectEntities(
		const QString &text,
		const EntitiesInText &entities) {
	const auto parsed = TextUtilities::ParseEntities(text, kParseFlags);
	const auto expected = TextWithEntities{ text, entities };
	return (parsed == expected)
		? QString()
		: u"got %1, expected %2"_q.arg(Describe(parsed), Describe(expected));
}

[[nodiscard]] QString ExpectFolded(
		const QString &text,
		const QString &expected) {
	const auto folded = TextUtilities::RemoveAccents(text);
	return (folded == expected)
		? QString()
		: u"'%1' folded to '%2', expected '%3'"_q.arg(
			Escaped(text),
			Escaped(folded),
			Escaped(expected));
}

[[nodiscard]] QString ExpectWords(
		const QString &query,
		const QStringList &expected,
		const QRegularExpression *splitter = nullptr) {
	const auto words = TextUtilities::PrepareSearchWords(query, splitter);
	return (words == expected)
		? QString()
		: u"'%1' gave [%2], expected [%3]"_q.arg(
			Escaped(query),
			Escaped(words.join(u","_q)),
			Escaped(expected.join(u","_q)));
}

[[nodiscard]] QString CheckKnownBareDomain() {
	return ExpectEntities(
		u"Visit telegram.org now"_q,
		{ EntityInText(EntityType::Url, 6, 12) });
}

[[nodiscard]] QString CheckCyrillicDomain() {
	return ExpectEntities(
		u"site \u043F\u0440\u0438\u043C\u0435\u0440.\u0440\u0444."_q,
		{ EntityInText(EntityType::Url, 5, 9) });
}

[[nodiscard]] QString CheckUnknownBareSuffix() {
	return ExpectEntities(u"Read notes.txt and telegram.app"_q, {});
}

[[nodiscard]] QString CheckExplicitProtocol() {
	return FirstFailure({
		ExpectEntities(
			u"Go https://example.unknownsuffix/path?x=1."_q,
			{ EntityInText(EntityType::Url, 3, 38) }),
		ExpectEntities(u"gopher://telegram.org"_q, {}),
	});
}

[[nodiscard]] QString CheckAfterSupplementary() {
	return ExpectEntities(
		u"\U0001F600 telegram.org"_q,
		{ EntityInText(EntityType::Url, 3, 12) });
}

[[nodiscard]] QString CheckPrecomposedAccents() {
	return ExpectFolded(
		u"Caf\u00E9 \u00C5ngstr\u00F6m"_q,
		u"Cafe angstrom"_q);
}

[[nodiscard]] QString CheckCyrillicAccents() {
	return ExpectFolded(
		u"\u0451\u043B\u043A\u0430"_q,
		u"\u0435\u043B\u043A\u0430"_q);
}

[[nodiscard]] QString CheckCombiningMarks() {
	return ExpectFolded(u"e\u0301x"_q, u"ex"_q);
}

[[nodiscard]] QString CheckUnmappedCharacters() {
	return ExpectFolded(u"a\U0001F600b"_q, u"a\U0001F600b"_q);
}

[[nodiscard]] QString CheckSearchNormalization() {
	const auto commas = QRegularExpression(u","_q);
	return FirstFailure({
		ExpectWords(
			u"  Hello, WORLD-wide  "_q,
			{ u"hello"_q, u"world"_q, u"wide"_q }),
		ExpectWords(u"Caf\u00E9 \u00DCber"_q, { u"cafe"_q, u"uber"_q }),
		ExpectWords(
			u"One,  Two  ,   ,Three"_q,
			{ u"one"_q, u"two"_q, u"three"_q },
			&commas),
	});
}

[[nodiscard]] QString Describe(const TextWithTags &value) {
	auto result = u"'%1'"_q.arg(Escaped(value.text));
	for (const auto &tag : value.tags) {
		result += u" (%1,%2,%3)"_q
			.arg(tag.offset)
			.arg(tag.length)
			.arg(Escaped(tag.id));
	}
	return result;
}

[[nodiscard]] TextWithTags BoldBase() {
	return { u"ab bold cd"_q, { { 3, 4, Ui::InputField::kTagBold } } };
}

[[nodiscard]] QString IdentityMimeTag(QStringView tag) {
	return tag.toString();
}

[[nodiscard]] not_null<Ui::InputField*> CreateField(
		not_null<QWidget*> parent,
		const TextWithTags &initial) {
	const auto result = Ui::CreateChild<Ui::InputField>(
		parent.get(),
		st::defaultInputField,
		Ui::InputField::Mode::MultiLine);
	result->resize(400, 200);
	result->setTextWithTags(initial, Ui::InputField::HistoryAction::Clear);
	return result;
}

void Select(not_null<Ui::InputField*> field, int from, int till) {
	auto cursor = field->textCursor();
	cursor.setPosition(from);
	cursor.setPosition(till, QTextCursor::KeepAnchor);
	field->setTextCursor(cursor);
}

void Insert(
		not_null<Ui::InputField*> field,
		int position,
		const QString &text) {
	Select(field, position, position);
	field->rawTextEdit()->insertPlainText(text);
}

void SendInputMethod(
		not_null<Ui::InputField*> field,
		const InputMethodRow &row) {
	Select(field, row.from, row.till);
	auto event = QInputMethodEvent(
		row.preedit,
		row.attributes ? row.attributes(field) : InputMethodAttributes());
	event.setCommitString(
		row.commit,
		row.replacementStart,
		row.replacementLength);
	QCoreApplication::sendEvent(field->rawTextEdit(), &event);
}

void Paste(
		not_null<Ui::InputField*> field,
		int from,
		int till,
		TextWithTags &&text) {
	Select(field, from, till);
	QGuiApplication::clipboard()->setMimeData(
		TextUtilities::MimeDataFromText(std::move(text)).release());
	field->rawTextEdit()->paste();
}

[[nodiscard]] QString ExpectExport(
		not_null<const Ui::InputField*> field,
		const TextWithTags &expected) {
	const auto &exported = field->getTextWithTags();
	return (exported == expected)
		? QString()
		: u"got %1, expected %2"_q.arg(
			Describe(exported),
			Describe(expected));
}

[[nodiscard]] QString CheckLeftEdgeInsertion() {
	auto parent = Ui::RpWidget();
	const auto field = CreateField(&parent, BoldBase());
	Insert(field, 3, u"X"_q);
	return ExpectExport(
		field,
		{ u"ab Xbold cd"_q, { { 4, 4, Ui::InputField::kTagBold } } });
}

[[nodiscard]] QString CheckRightEdgeInsertion() {
	const auto &bold = Ui::InputField::kTagBold;
	auto parent = Ui::RpWidget();
	const auto digit = CreateField(&parent, BoldBase());
	Insert(digit, 7, u"7"_q);
	const auto separated = CreateField(&parent, BoldBase());
	Insert(separated, 7, u" Q"_q);
	return FirstFailure({
		ExpectExport(digit, { u"ab bold7 cd"_q, { { 3, 5, bold } } }),
		ExpectExport(separated, { u"ab bold Q cd"_q, { { 3, 4, bold } } }),
	});
}

[[nodiscard]] QString CheckInsertionInsideTag() {
	auto parent = Ui::RpWidget();
	const auto field = CreateField(&parent, BoldBase());
	Insert(field, 5, u" "_q);
	return ExpectExport(
		field,
		{ u"ab bo ld cd"_q, { { 3, 5, Ui::InputField::kTagBold } } });
}

[[nodiscard]] QString CheckMimeTags() {
	const auto &bold = Ui::InputField::kTagBold;
	const auto &italic = Ui::InputField::kTagItalic;
	auto parent = Ui::RpWidget();
	const auto inserted = CreateField(&parent, BoldBase());
	inserted->setTagMimeProcessor(IdentityMimeTag);
	Paste(inserted, 2, 2, { u"new"_q, { { 0, 3, italic } } });
	const auto filtered = CreateField(&parent, BoldBase());
	Paste(filtered, 2, 2, { u"new"_q, { { 0, 3, italic } } });
	const auto replaced = CreateField(&parent, BoldBase());
	replaced->setTagMimeProcessor(IdentityMimeTag);
	Paste(replaced, 4, 6, { u"xy"_q, { { 0, 2, italic } } });
	const auto split = TextWithTags{
		u"ab bxyd cd"_q,
		{ { 3, 1, bold }, { 4, 2, italic }, { 6, 1, bold } },
	};
	return FirstFailure({
		ExpectExport(
			inserted,
			{ u"abnew bold cd"_q, { { 2, 3, italic }, { 6, 4, bold } } }),
		ExpectExport(filtered, { u"abnew bold cd"_q, { { 6, 4, bold } } }),
		ExpectExport(replaced, split),
	});
}

[[nodiscard]] QString CheckIncompatibleFormatting() {
	const auto &bold = Ui::InputField::kTagBold;
	const auto &code = Ui::InputField::kTagCode;
	const auto &pre = Ui::InputField::kTagPre;
	auto parent = Ui::RpWidget();
	const auto block = CreateField(
		&parent,
		{ u"x\ncode\ny"_q, { { 2, 4, pre } } });
	block->setTagMimeProcessor(IdentityMimeTag);
	Paste(block, 4, 4, { u"BB"_q, { { 0, 2, bold } } });
	const auto toggled = CreateField(&parent, BoldBase());
	Select(toggled, 2, 5);
	toggled->toggleCurrentMarkdownTag(code);
	return FirstFailure({
		ExpectExport(block, { u"x\ncoBBde\ny"_q, { { 2, 6, pre } } }),
		ExpectExport(
			toggled,
			{ u"ab bold cd"_q, { { 2, 3, code }, { 5, 2, bold } } }),
	});
}

[[nodiscard]] QString CheckUnicodeBoundaries() {
	const auto &bold = Ui::InputField::kTagBold;
	const auto initial = TextWithTags{
		u"a\U0001D400b"_q,
		{ { 1, 2, bold } },
	};
	auto parent = Ui::RpWidget();
	const auto letter = CreateField(&parent, initial);
	Insert(letter, 3, u"c"_q);
	const auto supplementary = CreateField(&parent, initial);
	Insert(supplementary, 3, u"\U0001D401"_q);
	const auto digit = CreateField(&parent, initial);
	Insert(digit, 3, u"\U0001D7CE"_q);
	const auto symbol = CreateField(&parent, initial);
	Insert(symbol, 3, u"\U0001D6C1"_q);
	return FirstFailure({
		ExpectExport(letter, { u"a\U0001D400cb"_q, { { 1, 3, bold } } }),
		ExpectExport(
			supplementary,
			{ u"a\U0001D400\U0001D401b"_q, { { 1, 4, bold } } }),
		ExpectExport(
			digit,
			{ u"a\U0001D400\U0001D7CEb"_q, { { 1, 4, bold } } }),
		ExpectExport(
			symbol,
			{ u"a\U0001D400\U0001D6C1b"_q, { { 1, 2, bold } } }),
	});
}

[[nodiscard]] QString CheckFieldUndo() {
	const auto &bold = Ui::InputField::kTagBold;
	auto parent = Ui::RpWidget();
	const auto field = CreateField(&parent, BoldBase());
	Insert(field, 7, u"!"_q);
	const auto inserted = ExpectExport(
		field,
		{ u"ab bold! cd"_q, { { 3, 4, bold } } });
	field->undo();
	const auto uncorrected = ExpectExport(
		field,
		{ u"ab bold! cd"_q, { { 3, 5, bold } } });
	field->undo();
	return FirstFailure({
		inserted,
		uncorrected,
		ExpectExport(field, BoldBase()),
	});
}

[[nodiscard]] not_null<Ui::InputField*> CreateInputMethodField(
		not_null<QWidget*> parent,
		const InputMethodRow &row) {
	const auto result = CreateField(parent, row.initial);
	if (row.breakAt >= 0) {
		Insert(result, row.breakAt, u"\n"_q);
	}
	if (row.maxLength > 0) {
		result->setMaxLength(row.maxLength);
	}
	if (row.setup) {
		row.setup(result);
	}
	return result;
}

[[nodiscard]] bool IsSplice(
		QStringView before,
		QStringView after,
		int position,
		int removed,
		int added) {
	return (position >= 0)
		&& (removed >= 0)
		&& (added >= 0)
		&& (position + removed <= before.size())
		&& (position + added <= after.size())
		&& (before.first(position) == after.first(position))
		&& (before.sliced(position + removed)
			== after.sliced(position + added));
}

void AddRowFailure(
		QStringList &failures,
		const InputMethodRow &row,
		const QString &failure) {
	if (!failure.isEmpty()) {
		failures.push_back(QString::fromLatin1(row.name) + u": "_q + failure);
	}
}

[[nodiscard]] QString CheckInputMethodCommits() {
	const auto &bold = Ui::InputField::kTagBold;
	const auto &italic = Ui::InputField::kTagItalic;
	const auto edge = TextWithTags{ u"a\U0001D400Z"_q, { { 1, 2, bold } } };
	const auto tail = TextWithTags{ u"a\U0001D400b"_q, { { 1, 2, bold } } };
	const auto end = TextWithTags{ u"a\U0001D400"_q, { { 1, 2, bold } } };
	const auto mixed = TextWithTags{
		u"a\U0001D400\U0001D402Z"_q,
		{ { 1, 2, bold }, { 3, 2, italic } },
	};
	const auto rows = std::vector<InputMethodRow>{
		{
			.name = "letter",
			.initial = edge,
			.breakAt = 3,
			.commit = u"\U0001D401"_q,
			.expected = { u"a\U0001D400\U0001D401\nZ"_q, { { 1, 4, bold } } },
		},
		{
			.name = "space",
			.initial = edge,
			.breakAt = 3,
			.commit = u" "_q,
			.expected = { u"a\U0001D400 \nZ"_q, { { 1, 2, bold } } },
		},
		{
			.name = "exclamation",
			.initial = edge,
			.breakAt = 3,
			.commit = u"!"_q,
			.expected = { u"a\U0001D400!\nZ"_q, { { 1, 2, bold } } },
		},
		{
			.name = "ascii",
			.initial = edge,
			.breakAt = 3,
			.commit = u"B"_q,
			.expected = { u"a\U0001D400B\nZ"_q, { { 1, 3, bold } } },
		},
		{
			.name = "symbol-before-text",
			.initial = tail,
			.commit = u"\U0001D6C1"_q,
			.expected = { u"a\U0001D400\U0001D6C1b"_q, { { 1, 2, bold } } },
		},
		{
			.name = "symbol-at-end",
			.initial = end,
			.commit = u"\U0001D6C1"_q,
			.expected = { u"a\U0001D400\U0001D6C1"_q, { { 1, 2, bold } } },
		},
		{
			.name = "letters-before-italic",
			.initial = mixed,
			.breakAt = 5,
			.commit = u"abc"_q,
			.expected = {
				u"a\U0001D400abc\U0001D402\nZ"_q,
				{ { 1, 5, bold }, { 6, 2, italic } },
			},
		},
		{
			.name = "preedit",
			.initial = edge,
			.breakAt = 3,
			.preedit = u"draft"_q,
			.expected = { u"a\U0001D400\nZ"_q, { { 1, 2, bold } } },
		},
		{
			.name = "preedit-no-newlines",
			.initial = edge,
			.breakAt = 3,
			.preedit = u"draft"_q,
			.expected = { u"a\U0001D400\nZ"_q, { { 1, 2, bold } } },
			.setup = [](not_null<Ui::InputField*> field) {
				field->setMode(Ui::InputField::Mode::NoNewlines);
			},
		},
		{
			.name = "selection",
			.initial = tail,
			.till = 4,
			.commit = u"x"_q,
			.expected = { u"a\U0001D400x"_q, { { 1, 3, bold } } },
		},
		{
			.name = "relative",
			.initial = tail,
			.from = 4,
			.till = 4,
			.commit = u"x"_q,
			.replacementStart = -1,
			.replacementLength = 1,
			.expected = { u"a\U0001D400x"_q, { { 1, 2, bold } } },
		},
		{
			.name = "gap-limit",
			.initial = { u"abcde"_q },
			.maxLength = 5,
			.till = 4,
			.commit = u"WXYZ"_q,
			.replacementStart = -2,
			.replacementLength = 1,
			.expected = { u"aWXce"_q },
		},
	};
	auto failures = QStringList();
	for (const auto &row : rows) {
		auto parent = Ui::RpWidget();
		const auto field = CreateInputMethodField(&parent, row);
		SendInputMethod(field, row);
		AddRowFailure(failures, row, ExpectExport(field, row.expected));
	}
	return failures.join(u"; "_q);
}

[[nodiscard]] InputMethodAttributes MoveToFirstBlock(
		not_null<Ui::InputField*>) {
	return {
		QInputMethodEvent::Attribute(QInputMethodEvent::Selection, -2, 0),
	};
}

[[nodiscard]] InputMethodAttributes MimeDataAttributes(QMimeData *payload) {
	return {
		QInputMethodEvent::Attribute(
			QInputMethodEvent::MimeData,
			0,
			0,
			QVariant::fromValue(payload)),
	};
}

[[nodiscard]] auto RejectedMimeAt(int position)
-> Fn<InputMethodAttributes(not_null<Ui::InputField*>)> {
	return [=](not_null<Ui::InputField*> field) {
		return MimeDataAttributes(new RejectedMime(field, position));
	};
}

[[nodiscard]] auto ServicesPayload(TextWithTags payload)
-> Fn<InputMethodAttributes(not_null<Ui::InputField*>)> {
	return [=](not_null<Ui::InputField*> field) {
		const auto data = TextUtilities::MimeDataFromText(
			TextWithTags(payload)).release();
		data->setParent(field);
		return MimeDataAttributes(data);
	};
}

[[nodiscard]] Fn<void(not_null<Ui::InputField*>)> MoveCaretOnUndoAvailable(
		int position) {
	return [=](not_null<Ui::InputField*> field) {
		const auto kept = field->lifetime().make_state<QTextCursor>();
		QObject::connect(
			field->rawTextEdit(),
			&QTextEdit::undoAvailable,
			field,
			[=] {
				*kept = field->textCursor();
				Select(field, position, position);
			},
			Qt::SingleShotConnection);
	};
}

void QueryPasteOnCommand(not_null<Ui::InputField*> field) {
	QGuiApplication::clipboard()->setText(u"clipboard"_q);
	const auto edit = field->rawTextEdit();
	QObject::connect(
		edit->document(),
		&QTextDocument::undoCommandAdded,
		field,
		[=] { edit->canPaste(); },
		Qt::SingleShotConnection);
}

[[nodiscard]] QString CheckInputMethodChanges() {
	const auto &bold = Ui::InputField::kTagBold;
	const auto &italic = Ui::InputField::kTagItalic;
	const auto gap = InputMethodRow{
		.name = "gap",
		.initial = { u"abcde"_q },
		.till = 4,
		.commit = u"WXYZ"_q,
		.replacementStart = -2,
		.replacementLength = 1,
		.expected = { u"aWXYZce"_q },
		.changes = u"(3,1,0),(1,1,4)"_q,
	};
	auto limited = gap;
	limited.name = "gap-limit";
	limited.maxLength = 5;
	limited.expected = { u"aWXce"_q };
	limited.changes = u"(3,1,0),(1,1,2)"_q;
	auto undone = limited;
	undone.name = "undo-redo";
	undone.undone = TextWithTags{ u"abcde"_q };
	undone.changes = u"(3,1,0),(1,1,2),(1,3,3),(1,3,3)"_q;
	const auto emptyRelative = InputMethodRow{
		.name = "empty-relative",
		.initial = { u"abcXYZ"_q },
		.from = 1,
		.till = 2,
		.replacementStart = 3,
		.replacementLength = 3,
		.expected = { u"acXYZ"_q },
		.changes = u"(1,1,0)"_q,
	};
	auto emptyRelativeBreak = emptyRelative;
	emptyRelativeBreak.name = "empty-relative-break";
	emptyRelativeBreak.breakAt = 3;
	emptyRelativeBreak.expected = { u"ac\nXYZ"_q };
	const auto canPaste = InputMethodRow{
		.name = "can-paste",
		.initial = { u"aXYcd"_q },
		.maxLength = 6,
		.from = 1,
		.till = 1,
		.commit = u"XY"_q,
		.expected = { u"aXXYcd"_q },
		.changes = u"(1,0,1)"_q,
		.setup = QueryPasteOnCommand,
	};
	auto canPasteBold = canPaste;
	canPasteBold.name = "can-paste-bold";
	canPasteBold.initial = { u"aXbcd"_q, { { 1, 1, bold } } };
	canPasteBold.maxLength = 5;
	canPasteBold.commit = u"X"_q;
	canPasteBold.expected = canPasteBold.initial;
	canPasteBold.changes = QString();
	const auto full = InputMethodRow{
		.name = "full",
		.initial = { u"ABCDE"_q },
		.maxLength = 5,
		.from = 1,
		.till = 1,
		.commit = u"x"_q,
		.expected = { u"ABCDE"_q },
	};
	const auto collapsedQuote = InputMethodRow{
		.name = "collapsed-quote",
		.from = 0,
		.till = 0,
		.commit = u"x"_q,
		.expected = {
			u"x\nP\nQ"_q,
			{ { 2, 1, Ui::InputField::kTagBlockquoteCollapsed } },
		},
		.changes = u"(0,0,2)"_q,
		.setup = [](not_null<Ui::InputField*> field) {
			field->setCustomTextContext({});
			field->setTextWithTags(
				{
					u"PQ"_q,
					{ { 0, 1, Ui::InputField::kTagBlockquoteCollapsed } },
				},
				Ui::InputField::HistoryAction::Clear);
		},
	};
	const auto keycap = InputMethodRow{
		.name = "keycap",
		.initial = { u"abc\uFE0F\u20E3 tail"_q },
		.commit = u"#"_q,
		.expected = { u"abc#\uFE0F\u20E3 tail"_q },
		.changes = u"(3,2,1)"_q,
	};
	const auto keycapSameLength = InputMethodRow{
		.name = "keycap-same-length",
		.initial = { u"A\uFE0F\u20E3Z"_q },
		.from = 1,
		.till = 1,
		.commit = u"x1"_q,
		.expected = { u"Ax1\uFE0F\u20E3Z"_q },
		.changes = u"(1,2,2)"_q,
	};
	const auto mimeRejected = InputMethodRow{
		.name = "mime-rejected",
		.initial = { u"aXbcd"_q, { { 1, 1, bold } } },
		.from = 1,
		.till = 1,
		.commit = u"X"_q,
		.expected = { u"aXXbcd"_q, { { 2, 1, bold } } },
		.changes = u"(1,0,1)"_q,
		.splices = false,
		.attributes = RejectedMimeAt(1),
	};
	const auto tagged = TextWithTags{ u"xy"_q, { { 0, 2, italic } } };
	const auto servicesTagged = InputMethodRow{
		.name = "services-tagged",
		.initial = BoldBase(),
		.from = 4,
		.till = 6,
		.commit = u"xy"_q,
		.expected = {
			u"ab bxyd cd"_q,
			{ { 3, 1, bold }, { 4, 2, italic }, { 6, 1, bold } },
		},
		.undone = BoldBase(),
		.changes = u"(4,2,2),(4,2,2),(4,2,2)"_q,
		.setup = [](not_null<Ui::InputField*> field) {
			field->setTagMimeProcessor(IdentityMimeTag);
		},
		.attributes = ServicesPayload(tagged),
	};
	const auto servicesPlain = InputMethodRow{
		.name = "services-plain",
		.initial = BoldBase(),
		.from = 6,
		.till = 7,
		.commit = u"x!"_q,
		.expected = { u"ab bolx! cd"_q, { { 3, 4, bold } } },
		.changes = u"(6,1,2)"_q,
		.attributes = ServicesPayload({ u"x!"_q }),
	};
	const auto refusedLetter = InputMethodRow{
		.name = "services-refused-letter",
		.initial = { u"a\U0001D400Z"_q, { { 1, 2, bold } } },
		.breakAt = 3,
		.commit = u"\U0001D401"_q,
		.expected = { u"a\U0001D400\U0001D401\nZ"_q, { { 1, 4, bold } } },
		.changes = u"(3,0,2)"_q,
		.attributes = RejectedMimeAt(3),
	};
	auto refusedSpace = refusedLetter;
	refusedSpace.name = "services-refused-space";
	refusedSpace.commit = u" "_q;
	refusedSpace.expected = { u"a\U0001D400 \nZ"_q, { { 1, 2, bold } } };
	refusedSpace.changes = u"(3,0,1)"_q;
	const auto typed = [](InputMethodRow row, const char *name) {
		row.name = name;
		row.typed = true;
		return row;
	};
	const auto committed = [](InputMethodRow row, const char *name) {
		row.name = name;
		row.splices = true;
		row.attributes = nullptr;
		return row;
	};
	const auto pasted = [&](
			InputMethodRow row,
			const char *name,
			TextWithTags text) {
		row.paste = std::move(text);
		return committed(std::move(row), name);
	};
	const auto rows = std::vector<InputMethodRow>{
		{
			.name = "caret",
			.initial = { u"a\U0001D400b"_q, { { 1, 2, bold } } },
			.commit = u"x"_q,
			.expected = { u"a\U0001D400xb"_q, { { 1, 3, bold } } },
			.changes = u"(3,0,1)"_q,
		},
		{
			.name = "preedit",
			.initial = { u"a\U0001D400Z"_q, { { 1, 2, bold } } },
			.breakAt = 3,
			.preedit = u"draft"_q,
			.expected = { u"a\U0001D400\nZ"_q, { { 1, 2, bold } } },
			.changes = u"(4,0,0)"_q,
		},
		gap,
		limited,
		undone,
		emptyRelative,
		emptyRelativeBreak,
		{
			.name = "empty-relative-cross-block",
			.initial = { u"PQabc"_q },
			.breakAt = 2,
			.from = 4,
			.till = 5,
			.replacementStart = -4,
			.replacementLength = 99,
			.expected = { u"PQ\nac"_q },
			.changes = u"(4,1,0)"_q,
			.setup = [](not_null<Ui::InputField*> field) {
				field->setMode(Ui::InputField::Mode::NoNewlines);
			},
		},
		full,
		collapsedQuote,
		{
			.name = "null-cursor",
			.initial = { u"abc"_q },
			.commit = u"x"_q,
			.expected = { u"abc"_q },
			.setup = [](not_null<Ui::InputField*> field) {
				field->setTextCursor(QTextCursor());
			},
		},
		keycap,
		keycapSameLength,
		mimeRejected,
		canPaste,
		canPasteBold,
		{
			.name = "undo-available",
			.initial = { u"abXXcde"_q },
			.maxLength = 7,
			.from = 1,
			.till = 2,
			.commit = u"XX"_q,
			.expected = { u"aXXcXde"_q },
			.changes = u"(1,1,0),(4,0,1)"_q,
			.setup = MoveCaretOnUndoAvailable(5),
		},
		{
			.name = "width-change",
			.initial = { u"abcdefg"_q },
			.maxLength = 7,
			.from = 1,
			.till = 2,
			.commit = u"WX"_q,
			.replacementLength = 3,
			.expected = { u"acdeWfg"_q },
			.changes = u"(1,1,0),(4,0,1)"_q,
			.setup = MoveCaretOnUndoAvailable(5),
		},
		{
			.name = "fresh-ambiguity",
			.initial = { u"aXbc"_q },
			.breakAt = 2,
			.maxLength = 5,
			.from = 4,
			.till = 5,
			.commit = u"XX"_q,
			.replacementStart = -2,
			.expected = { u"aXX\nb"_q },
			.changes = u"(4,1,0),(2,0,1)"_q,
			.setup = [](not_null<Ui::InputField*> field) {
				field->document()->clearUndoRedoStacks();
			},
		},
		{
			.name = "merged-edit",
			.initial = { u"PabcY"_q },
			.breakAt = 1,
			.commit = u"b"_q,
			.expected = { u"P\nabcdY"_q },
			.changes = u"(3,2,3),(2,0,0)"_q,
			.setup = [](not_null<Ui::InputField*> field) {
				const auto document = field->rawTextEdit()->document();
				QObject::connect(
					document,
					&QTextDocument::undoCommandAdded,
					field,
					[=] {
						auto cursor = QTextCursor(document);
						cursor.setPosition(4);
						cursor.setPosition(6, QTextCursor::KeepAnchor);
						cursor.insertText(u"cd"_q);
					},
					Qt::SingleShotConnection);
			},
			.attributes = MoveToFirstBlock,
		},
		{
			.name = "capped",
			.initial = { u"Pwrod tail"_q },
			.breakAt = 1,
			.maxLength = 11,
			.commit = u"x"_q,
			.expected = { u"P\nwrod tail"_q },
			.changes = u"(2,0,0)"_q,
			.attributes = MoveToFirstBlock,
		},
		typed(full, "full-typed"),
		typed(collapsedQuote, "collapsed-quote-typed"),
		typed(keycap, "keycap-typed"),
		typed(keycapSameLength, "keycap-same-length-typed"),
		servicesTagged,
		pasted(servicesTagged, "services-tagged-paste", tagged),
		servicesPlain,
		pasted(servicesPlain, "services-plain-paste", { u"x!"_q }),
		refusedLetter,
		committed(refusedLetter, "services-refused-letter-commit"),
		refusedSpace,
		committed(refusedSpace, "services-refused-space-commit"),
		committed(mimeRejected, "mime-rejected-commit"),
	};
	auto failures = QStringList();
	for (const auto &row : rows) {
		auto parent = Ui::RpWidget();
		const auto field = CreateInputMethodField(&parent, row);
		const auto document = field->rawTextEdit()->document();
		auto documents = QStringList{ document->toRawText() };
		auto changes = std::vector<std::array<int, 3>>();
		auto lifetime = rpl::lifetime();
		field->documentContentsChanges(
		) | rpl::on_next([&](const auto &value) {
			const auto &[position, removed, added] = value;
			changes.push_back({ position, removed, added });
			documents.push_back(document->toRawText());
		}, lifetime);
		if (row.typed) {
			Insert(field, row.from, row.commit);
		} else if (row.paste) {
			Paste(field, row.from, row.till, TextWithTags(*row.paste));
		} else {
			SendInputMethod(field, row);
		}
		if (row.undone) {
			field->undo();
			AddRowFailure(failures, row, ExpectExport(field, *row.undone));
			field->redo();
		}
		const auto exported = field->getTextWithTags();
		auto list = QStringList();
		auto spliced = true;
		for (auto i = 0; i != int(changes.size()); ++i) {
			const auto &[position, removed, added] = changes[i];
			list.push_back(u"(%1,%2,%3)"_q
				.arg(position)
				.arg(removed)
				.arg(added));
			spliced = spliced
				&& (!row.splices
					|| IsSplice(
						documents[i],
						documents[i + 1],
						position,
						removed,
						added));
		}
		const auto got = list.join(u","_q);
		const auto ok = (exported == row.expected)
			&& (got == row.changes)
			&& spliced;
		AddRowFailure(
			failures,
			row,
			ok
				? QString()
				: u"got %1 with [%2]%3, expected %4 with [%5]"_q.arg(
					Describe(exported),
					got,
					spliced ? QString() : u" (not a splice)"_q,
					Describe(row.expected),
					row.changes));
	}
	return failures.join(u"; "_q);
}

[[nodiscard]] Ui::Text::String MakeText(const QString &text) {
	return Ui::Text::String(st::defaultTextStyle, text);
}

[[nodiscard]] QRect Band(int line, int count = 1) {
	return QRect(
		kCanvas.x(),
		kOrigin.y() + line * kLineHeight,
		kCanvas.width(),
		count * kLineHeight);
}

[[nodiscard]] QImage Blank() {
	auto result = QImage(kCanvas.size(), QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	return result;
}

[[nodiscard]] QImage Render(
		const Ui::Text::String &text,
		const Ui::Text::PaintContext &context,
		QColor pen = Qt::black) {
	auto result = Blank();
	auto p = QPainter(&result);
	p.setPen(pen);
	text.draw(p, context);
	p.end();
	return result;
}

[[nodiscard]] QRect ChangedBounds(
		const QImage &a,
		const QImage &b,
		QRect area = kCanvas) {
	auto result = QRect();
	for (auto y = area.top(); y <= area.bottom(); ++y) {
		for (auto x = area.left(); x <= area.right(); ++x) {
			if (a.pixel(x, y) != b.pixel(x, y)) {
				result |= QRect(x, y, 1, 1);
			}
		}
	}
	return result;
}

[[nodiscard]] QRect InkBounds(const QImage &image, QRect area = kCanvas) {
	return ChangedBounds(image, Blank(), area);
}

[[nodiscard]] QString Describe(QRect rect) {
	return rect.isEmpty()
		? u"none"_q
		: u"(%1,%2,%3,%4)"_q
			.arg(rect.x())
			.arg(rect.y())
			.arg(rect.width())
			.arg(rect.height());
}

[[nodiscard]] QString ExpectBounds(
		const QString &what,
		QRect bounds,
		QRect expected) {
	return (bounds == expected)
		? QString()
		: u"%1 %2, expected %3"_q
			.arg(what)
			.arg(Describe(bounds))
			.arg(Describe(expected));
}

[[nodiscard]] QString ExpectInk(
		const QString &what,
		const QImage &image,
		QRect area = kCanvas) {
	return InkBounds(image, area).isEmpty()
		? (what + u" has no ink"_q)
		: QString();
}

[[nodiscard]] QString ExpectInkWithin(
		const QString &what,
		const QImage &image,
		QRect area) {
	const auto ink = InkBounds(image);
	return ink.isEmpty()
		? (what + u" has no ink"_q)
		: !area.contains(ink)
		? u"%1 ink %2 outside %3"_q
			.arg(what)
			.arg(Describe(ink))
			.arg(Describe(area))
		: QString();
}

[[nodiscard]] QString ExpectPixel(
		const QString &what,
		const QImage &image,
		QPoint point,
		QRgb expected) {
	const auto pixel = image.pixel(point);
	return (pixel == expected)
		? QString()
		: u"%1 pixel at (%2,%3) is %4, expected %5"_q
			.arg(what)
			.arg(point.x())
			.arg(point.y())
			.arg(pixel, 8, 16, QChar('0'))
			.arg(expected, 8, 16, QChar('0'));
}

[[nodiscard]] QString Describe(const SymbolHit &hit) {
	return u"(%1,%2,%3)"_q
		.arg(hit.symbol)
		.arg(hit.upon ? u"true"_q : u"false"_q)
		.arg(hit.after ? u"true"_q : u"false"_q);
}

[[nodiscard]] QString ExpectHit(
		const Ui::Text::String &text,
		int width,
		QPoint point,
		const SymbolHit &expected) {
	auto request = Ui::Text::StateRequest();
	request.flags = Ui::Text::StateRequest::Flag::LookupSymbol;
	const auto state = text.getState(point, width, request);
	const auto hit = SymbolHit{
		.symbol = int(state.symbol),
		.upon = state.uponSymbol,
		.after = state.afterSymbol,
	};
	return (hit == expected)
		? QString()
		: u"(%1,%2) at width %3 hit %4, expected %5"_q
			.arg(point.x())
			.arg(point.y())
			.arg(width)
			.arg(Describe(hit))
			.arg(Describe(expected));
}

[[nodiscard]] QString Describe(
		const Ui::Text::String::DimensionsResult &dimensions) {
	auto lines = QStringList();
	for (const auto width : dimensions.lineWidths) {
		lines.push_back(QString::number(width));
	}
	return u"%1x%2 [%3]"_q
		.arg(dimensions.width)
		.arg(dimensions.height)
		.arg(lines.join(u","_q));
}

[[nodiscard]] QString ExpectDimensions(
		const Ui::Text::String &text,
		int width,
		const Ui::Text::String::DimensionsResult &expected) {
	const auto counted = text.countDimensions(
		Ui::Text::SimpleGeometry(width, 0, 0, false),
		{ .lineWidths = true });
	return (counted.width == expected.width
		&& counted.height == expected.height
		&& counted.lineWidths == expected.lineWidths)
		? QString()
		: u"at width %1 counted %2, expected %3"_q
			.arg(width)
			.arg(Describe(counted))
			.arg(Describe(expected));
}

[[nodiscard]] QString CheckWrapping() {
	const auto text = MakeText(u"alpha beta gamma"_q);
	const auto image = Render(
		text,
		{ .position = kOrigin, .availableWidth = 65 });
	return FirstFailure({
		ExpectDimensions(text, 65, { 63, 36, { 63, 45 } }),
		ExpectHit(text, 65, QPoint(2, 5), { 0, true, false }),
		ExpectHit(text, 65, QPoint(66, 5), { 10, false, true }),
		ExpectHit(text, 65, QPoint(2, 23), { 11, true, false }),
		ExpectInk(u"line 0"_q, image, Band(0)),
		ExpectInk(u"line 1"_q, image, Band(1)),
		ExpectInkWithin(u"wrapped render"_q, image, Band(0, 2)),
	});
}

[[nodiscard]] QString CheckTrailingSpaces() {
	const auto text = MakeText(u"alpha    beta"_q);
	auto context = Ui::Text::PaintContext{
		.position = kOrigin,
		.availableWidth = 35,
	};
	const auto plain = Render(text, context);
	context.selection = TextSelection(0, 9);
	const auto full = Render(text, context);
	context.fullWidthSelection = false;
	const auto partial = Render(text, context);
	const auto exported = MakeText(u"alpha   "_q).toString();
	return FirstFailure({
		ExpectDimensions(text, 35, { 33, 36, { 33, 27 } }),
		ExpectHit(text, 35, QPoint(36, 5), { 8, false, true }),
		ExpectHit(text, 35, QPoint(2, 23), { 9, true, false }),
		ExpectInk(u"line 0"_q, plain, Band(0)),
		ExpectBounds(
			u"selection [0,9) without full width changed"_q,
			ChangedBounds(plain, partial),
			QRect(4, 4, 33, 18)),
		ExpectBounds(
			u"full-width selection [0,9) changed"_q,
			ChangedBounds(plain, full),
			QRect(4, 4, 35, 18)),
		(exported == u"alpha"_q)
			? QString()
			: u"'alpha   ' exported as '%1'"_q.arg(exported),
	});
}

[[nodiscard]] QString CheckClipping() {
	const auto text = MakeText(u"alpha beta gamma delta epsilon"_q);
	auto context = Ui::Text::PaintContext{
		.position = kOrigin,
		.availableWidth = 51,
	};
	const auto full = Render(text, context);
	context.clip = Band(1);
	const auto clipped = Render(text, context);
	return FirstFailure({
		ExpectInk(u"full render line 0"_q, full, Band(0)),
		ExpectInk(u"full render line 1"_q, full, Band(1)),
		ExpectInk(u"full render line 2"_q, full, Band(2)),
		ExpectInk(u"full render line 3"_q, full, Band(3)),
		ExpectInk(u"full render line 4"_q, full, Band(4)),
		ExpectBounds(
			u"clipped render changed on line 1"_q,
			ChangedBounds(full, clipped, Band(1)),
			QRect()),
		ExpectInkWithin(u"clipped render"_q, clipped, Band(1)),
	});
}

[[nodiscard]] QString CheckElision() {
	const auto text = MakeText(u"alpha beta gamma delta epsilon"_q);
	auto context = Ui::Text::PaintContext{
		.position = kOrigin,
		.availableWidth = 51,
	};
	const auto full = Render(text, context);
	context.elisionLines = 1;
	const auto elided = Render(text, context);
	context.availableWidth = text.maxWidth();
	const auto fittingElided = Render(text, context);
	context.elisionLines = 0;
	const auto fitting = Render(text, context);
	const auto visible = Render(
		MakeText(u"alpha ..."_q),
		{ .position = kOrigin });
	const auto word = QRect(0, 4, 4 + 33, 18);
	const auto tail = QRect(4 + 36, 4, 50 - 36, 18);
	return FirstFailure({
		ExpectInkWithin(u"elided render"_q, elided, QRect(0, 4, 4 + 51, 18)),
		ExpectInk(u"full render first word"_q, full, word),
		ExpectBounds(
			u"elided render changed the first word"_q,
			ChangedBounds(full, elided, word),
			QRect()),
		ExpectInk(u"elided render after the first word"_q, elided, tail),
		ExpectBounds(
			u"elided render differs from 'alpha ...'"_q,
			ChangedBounds(visible, elided),
			QRect()),
		ExpectBounds(
			u"full render ink after the first word"_q,
			InkBounds(full, tail),
			QRect()),
		ExpectInk(u"render at max width"_q, fitting),
		ExpectBounds(
			u"elision at max width changed"_q,
			ChangedBounds(fitting, fittingElided),
			QRect()),
	});
}

[[nodiscard]] QString CheckBidiRuns() {
	const auto ltr = MakeText(u"abc \u0627\u0628\u062A def"_q);
	const auto rtl = MakeText(u"\u0627\u0628\u062A abc \u062B\u062C\u062D"_q);
	auto context = Ui::Text::PaintContext{
		.position = kOrigin,
		.availableWidth = 70,
	};
	const auto plain = Render(rtl, context);
	context.selection = TextSelection(4, 7);
	const auto selected = Render(rtl, context);
	const auto firstWord = QRect(4 + 50, 4, 69 - 50, 18);
	const auto lastWord = QRect(4, 4, 23, 18);
	return FirstFailure({
		ExpectHit(ltr, 66, QPoint(2, 5), { 0, true, false }),
		ExpectHit(ltr, 66, QPoint(32, 5), { 6, true, false }),
		ExpectHit(ltr, 66, QPoint(48, 5), { 8, true, false }),
		ExpectHit(rtl, 70, QPoint(2, 5), { 10, true, true }),
		ExpectHit(rtl, 70, QPoint(28, 5), { 4, true, false }),
		ExpectHit(rtl, 70, QPoint(67, 5), { 0, true, true }),
		ExpectInk(u"plain render of [0,3)"_q, plain, firstWord),
		ExpectInk(u"plain render of [8,11)"_q, plain, lastWord),
		ExpectBounds(
			u"selection [4,7) changed"_q,
			ChangedBounds(plain, selected),
			QRect(30, 4, 21, 18)),
	});
}

[[nodiscard]] QString CheckSelection() {
	const auto text = MakeText(u"alpha beta gamma"_q);
	auto context = Ui::Text::PaintContext{ .position = kOrigin };
	const auto plain = Render(text, context);
	context.selection = TextSelection(6, 10);
	const auto selected = Render(text, context);
	context.selection = TextSelection(6, 6);
	const auto collapsed = Render(text, context);
	const auto background = QPoint(41, 5);
	return FirstFailure({
		ExpectInk(u"plain render"_q, plain),
		ExpectBounds(
			u"selection [6,10) changed"_q,
			ChangedBounds(plain, selected),
			QRect(4 + 36, 4, 63 - 36, 18)),
		ExpectPixel(
			u"selected"_q,
			selected,
			background,
			st::defaultTextPalette.selectBg->c.rgba()),
		ExpectPixel(
			u"plain"_q,
			plain,
			background,
			QColor(Qt::transparent).rgba()),
		ExpectBounds(
			u"collapsed selection changed"_q,
			ChangedBounds(plain, collapsed),
			QRect()),
	});
}

[[nodiscard]] QString CheckNegativeControls() {
	const auto empty = MakeText(QString());
	const auto text = MakeText(u"alpha beta gamma"_q);
	const auto context = Ui::Text::PaintContext{ .position = kOrigin };
	return FirstFailure({
		ExpectBounds(
			u"empty text ink"_q,
			InkBounds(Render(empty, context)),
			QRect()),
		ExpectBounds(
			u"transparent pen ink"_q,
			InkBounds(Render(text, context, Qt::transparent)),
			QRect()),
		ExpectInk(u"black pen render"_q, Render(text, context)),
	});
}

[[nodiscard]] QString CheckMergedCaptions() {
	struct Case {
		QStringList parts;
		QString expected;
	};
	const auto cases = std::vector<Case>{
		{ { u"更新"_q, u"更新"_q, u"更新"_q }, u"更新"_q },
		{ { u"甲"_q, u"1"_q, u"甲"_q, u"1"_q }, u"甲\n\n1"_q },
		{ { u"👩‍👩‍👧"_q, u"👩‍👩‍👧"_q, u"👍🏽"_q, u"👍"_q },
			u"👩‍👩‍👧\n\n👍🏽\n\n👍"_q },
		{ { u"甲\n乙\n\n丙\n丁"_q, u"甲\n乙"_q, u"丁\n丙"_q },
			u"甲\n乙\n\n丙\n丁"_q },
		{ { u"上海\n摄影日记\n\n高清原图"_q, u"北京\n摄影日记\n\n高清原图"_q },
			u"上海\n摄影日记\n\n高清原图\n\n北京"_q },
		{ { u"  Test  A "_q, u"test A"_q, u"TES\u200BT A"_q, u"Test A!"_q,
			u"Ｔest A"_q, u"Test A！"_q },
			u"Test  A\n\nTest A!\n\nＴest A\n\nTest A！"_q },
		{ { u"- 上海\n\n\n\n• 北京"_q, u"上海"_q },
			u"- 上海\n\n• 北京\n\n上海"_q },
		{ { u"-\n补充说明"_q, u"-100"_q, u"---"_q },
			u"-\n补充说明\n\n-100\n\n---"_q },
		{ { u"#风景"_q, u"#街拍"_q, u"#夜景"_q, u"#旅行"_q, u"#街拍"_q },
			u"#风景\n\n#街拍\n\n#夜景\n\n#旅行"_q },
		{ { u"@alice"_q, u"@alice"_q, u"#拍摄，第一天"_q, u"#拍摄，第二天"_q },
			u"@alice\n\n#拍摄，第一天\n\n#拍摄，第二天"_q },
		{ { u"a@example.com"_q, u"b@example.com"_q },
			u"a@example.com\n\nb@example.com"_q },
		{ { u"今日更新 #图片 https://example.com/A"_q,
			u"今日更新 #视频 https://example.com/B"_q,
			u"今日更新 #图片 https://example.com/A"_q },
			u"今日更新 #图片 https://example.com/A\n#视频 https://example.com/B"_q },
		{ { u"今日更新 #图片 https://example.com/A"_q,
			u"今日更新 #图片 https://example.com/B"_q,
			u"今日更新 #视频 https://example.com/A"_q },
			u"今日更新 #图片 https://example.com/A\nhttps://example.com/B\n#视频"_q },
		{ { u"使用教程 https://example.com/A"_q, u"下载地址 https://example.com/A"_q },
			u"使用教程 https://example.com/A\n\n下载地址 https://example.com/A"_q },
		{ { u"https://t.me/+AbC"_q, u"https://t.me/+abc"_q,
			u"https://example.com/?a=A"_q, u"https://example.com/?a=a"_q,
			u"https://EXAMPLE.COM/?a=A"_q },
			u"https://t.me/+AbC\n\nhttps://t.me/+abc\n\nhttps://example.com/?a=A\n\nhttps://example.com/?a=a"_q },
	};
	for (const auto &[parts, expected] : cases) {
		auto texts = std::vector<TextWithEntities>();
		for (const auto &part : parts) {
			texts.push_back(TextWithEntities::Simple(part));
		}
		const auto actual = Api::SummarizeMergeCaptions(texts);
		if (actual.text != expected) {
			return u"got %1, expected %2"_q.arg(
				Escaped(actual.text),
				Escaped(expected));
		}
		const auto again = Api::SummarizeMergeCaptions({ actual, actual });
		if (again != actual) {
			return u"repeat changed %1 into %2"_q.arg(
				Describe(actual),
				Describe(again));
		}
	}
	return {};
}

[[nodiscard]] QString CheckMergedLinks() {
	const auto a = u"https://example.com/A"_q;
	const auto b = u"https://example.com/a"_q;
	const auto link = [&](const QString &url) {
		return TextWithEntities{
			u"  🔗 点击下载  "_q,
			{ { EntityType::CustomUrl, 5, 4, url } },
		};
	};
	const auto result = Api::SummarizeMergeCaptions({ link(a), link(b), link(a) });
	const auto expected = TextWithEntities{
		u"🔗 点击下载\n点击下载"_q,
		{
			{ EntityType::CustomUrl, 3, 4, a },
			{ EntityType::CustomUrl, 8, 4, b },
		},
	};
	if (result != expected) {
		return u"lost link or incorrect offset: %1"_q.arg(Describe(result));
	}
	const auto embedded = [&](const QString &url) {
		return TextWithEntities{
			u"请点击下载查看"_q,
			{ { EntityType::CustomUrl, 1, 4, url } },
		};
	};
	const auto both = Api::SummarizeMergeCaptions({ embedded(a), embedded(b) });
	if (both.text != u"请点击下载查看\n\n请点击下载查看"_q
		|| both.entities.size() != 2
		|| both.entities[0].data() != a
		|| both.entities[1].data() != b) {
		return u"embedded link targets changed"_q;
	}
	const auto longText = TextWithEntities{
		QString(4094, u'x') + u"链接文字👋"_q,
		{ { EntityType::CustomUrl, 4094, 4, a } },
	};
	const auto chunks = Api::AlbumMerge::SplitText(longText);
	if (chunks.size() != 2 || chunks[0].text.size() != 4094
		|| TextWithEntities{ chunks[0] }.append(chunks[1]) != longText) {
		return u"link split across messages"_q;
	}
	const auto rich = Api::DedupeMergeText({
		u"上海\n上海\n摄影👋\n点击下载"_q,
		{
			{ EntityType::Bold, 6, 2 },
			{ EntityType::CustomUrl, 11, 4, a },
		},
	});
	if (rich != TextWithEntities{
			u"上海\n摄影👋\n点击下载"_q,
			{
				{ EntityType::Bold, 3, 2 },
				{ EntityType::CustomUrl, 8, 4, a },
			},
		}) {
		return u"rich text changed after removing a line"_q;
	}
	const auto emoji = Api::AlbumMerge::SplitText(
		TextWithEntities::Simple(u"abc👍🏽"_q),
		5);
	if (emoji.size() != 2 || emoji[1].text != u"👍🏽"_q) {
		return u"emoji split across messages"_q;
	}
	return {};
}

[[nodiscard]] Api::AlbumMerge::Item MergePhoto(
		uint64 id,
		QString caption = QString(),
		int source = -1) {
	return {
		.kind = Api::MergeAlbumKind::PhotoVideo,
		.photoId = id,
		.source = source,
		.text = TextWithEntities::Simple(caption),
	};
}

[[nodiscard]] QString CheckMergedMedia() {
	using namespace Api::AlbumMerge;
	using Kind = Api::MergeAlbumKind;
	const auto video = Item{ .kind = Kind::PhotoVideo, .documentId = 1 };
	const auto file = Item{ .kind = Kind::File, .documentId = 1 };
	const auto music = Item{ .kind = Kind::Music, .documentId = 1 };
	const auto mixed = Prepare({
		MergePhoto(1, u"原图"_q), video, MergePhoto(1, u"高清"_q), video,
		MergePhoto(2), MergePhoto(0), MergePhoto(0), file, file, music, music,
	}, 10, 1024);
	if (mixed.parts.size() != 3
		|| mixed.parts[0].media != std::vector<int>{ 0, 1, 4, 5, 6 }
		|| mixed.parts[0].text.text != u"原图\n\n高清"_q
		|| mixed.parts[1].media != std::vector<int>{ 7 }
		|| mixed.parts[2].media != std::vector<int>{ 9 }
		|| mixed.sources.size() != 11
		|| mixed.duplicates != 4) {
		return u"media identity or source mapping mismatch"_q;
	}
	auto input = std::vector<Item>();
	for (auto id = 1; id <= 5; ++id) {
		const auto item = Item{
			.kind = id == 5 ? Kind::Music : Kind::File,
			.documentId = uint64(id),
		};
		input.push_back(item);
		input.push_back(item);
	}
	const auto files = Prepare(input, 10, 1024);
	if (files.media != 5 || files.duplicates != 5 || files.parts.size() != 2
		|| files.parts[0].media != std::vector<int>{ 0, 2, 4, 6 }
		|| files.parts[1].media != std::vector<int>{ 8 }) {
		return u"file photos, videos, PDF, archive or song duplicated"_q;
	}
	auto zero = MergePhoto(0);
	zero.message = 1;
	auto other = zero;
	other.peer = 2;
	const auto partial = Prepare({ zero, zero, {}, {}, {}, other }, 10, 1024);
	if (partial.sources != std::vector<int>{ 0, 5 }
		|| partial.skipped != 3 || partial.parts.size() != 1
		|| !partial.parts[0].text.empty()
		|| partial.parts[0].media != std::vector<int>{ 0, 5 }) {
		return u"message identity, skips or partial selection changed"_q;
	}
	auto first = video;
	first.link = u"https://example.com/first"_q;
	first.text.text = u"上海"_q;
	auto second = video;
	second.link = u"https://example.com/second"_q;
	second.text.text = u"北京"_q;
	const auto linked = Prepare({ first, second, first }, 10, 1024);
	if (linked.parts.size() != 1 || linked.media != 1
		|| linked.parts[0].text.text != u"上海\n\n北京\n\n原消息1, 原消息2"_q
		|| linked.parts[0].text.entities.size() != 2
		|| linked.parts[0].text.entities[0].data() != first.link
		|| linked.parts[0].text.entities[1].data() != second.link) {
		return u"lost unique caption or source links"_q;
	}
	const auto text = Item{ .text = TextWithEntities::Simple(u"文字"_q) };
	if (!Prepare({ text, Item() }, 10, 1024).parts.empty()) {
		return u"no media should produce no groups"_q;
	}
	return {};
}

[[nodiscard]] QString CheckMergePacking() {
	using namespace Api::AlbumMerge;
	auto input = std::vector<Item>();
	for (auto i = 0; i < 30; ++i) {
		const auto album = i < 9 ? 0 : i < 19 ? 9 : i < 29 ? 19 : -1;
		input.push_back(MergePhoto(i + 1, {}, album));
	}
	input[9].text.text = u"第二册"_q;
	input[19].text.text = u"第三册"_q;
	const auto packed = Prepare(input, 10, 1024);
	if (packed.parts.size() != 3
		|| packed.parts[0].text.text != u"第二册"_q
		|| packed.parts[1].text.text != u"第三册"_q
		|| !packed.parts[2].text.empty()) {
		return u"9+10+10+1 changed caption ownership"_q;
	}
	for (auto g = 0; g < 3; ++g) {
		const auto &part = packed.parts[g];
		if (part.media.size() != 10) {
			return u"9+10+10+1 did not fill three albums"_q;
		}
		for (auto j = 0; j < 10; ++j) {
			if (part.media[j] != 10 * g + j) {
				return u"album crossing reordered or dropped a photo"_q;
			}
		}
	}
	input.resize(20);
	input.push_back(MergePhoto(1, u"暑假旅行"_q, 20));
	input.push_back(MergePhoto(11, {}, 20));
	const auto repeated = Prepare(input, 10, 1024);
	if (repeated.parts.size() != 3 || repeated.media != 20
		|| !repeated.parts[2].media.empty()
		|| repeated.parts[2].text.text != u"暑假旅行"_q) {
		return u"fully repeated album lost its final text"_q;
	}
	input.resize(10);
	input[9].text = {};
	input.push_back(MergePhoto(1, u"四季"_q, 10));
	for (auto i = 11; i <= 13; ++i) {
		input.push_back(MergePhoto(i, {}, 10));
	}
	const auto seasons = Prepare(input, 10, 1024);
	if (seasons.parts.size() != 2 || !seasons.parts[0].text.empty()
		|| seasons.parts[1].media != std::vector<int>{ 11, 12, 13 }
		|| seasons.parts[1].text.text != u"四季"_q) {
		return u"caption did not follow first newly included photo"_q;
	}
	input.resize(10);
	input[0].text.text = u"上海\n摄影日记\n\n高清原图"_q;
	input.push_back(Item{ .text = TextWithEntities::Simple(u"周末出游"_q) });
	input.push_back(MergePhoto(11, u"北京\n摄影日记\n\n高清原图"_q));
	const auto split = Prepare(input, 10, 1024);
	if (split.parts.size() != 2
		|| split.parts[0].text != input[0].text
		|| split.parts[1].text.text != u"周末出游\n\n北京"_q) {
		return u"nearest text or global caption deduplication failed"_q;
	}
	return {};
}

[[nodiscard]] QString CheckMergeLimits() {
	using namespace Api::AlbumMerge;
	for (const auto size : { 999, 1000, 1001 }) {
		const auto result = Prepare({ MergePhoto(1, QString(size, u'甲')) }, 10, 1000);
		if (result.parts.size() != (size == 1001 ? 2 : 1)
			|| result.parts[0].text.text.size() != std::min(size, 1000)
			|| (size == 1001 && result.parts[1].text.text != u"甲"_q)) {
			return u"caption limit changed"_q;
		}
	}
	const auto first = QString(600, u'a') + u"\n\n"_q + QString(300, u'b');
	const auto last = QString(500, u'c');
	const auto large = Prepare({
		MergePhoto(1, first + u"\n\n"_q + last),
	}, 10, 1000);
	if (large.parts.size() != 2 || large.parts[0].text.text != first
		|| large.parts[1].text.text != last) {
		return u"caption did not break at a paragraph"_q;
	}
	for (const auto size : { 4095, 4096, 4097 }) {
		const auto chunks = SplitText(TextWithEntities::Simple(QString(size, u'甲')));
		if (chunks.size() != (size == 4097 ? 2 : 1)
			|| chunks[0].text.size() != std::min(size, 4096)) {
			return u"standalone message limit changed"_q;
		}
	}
	const auto family = u"👨‍👩‍👧‍👦"_q;
	const auto parts = SplitText(TextWithEntities::Simple(
		QString(4095, u'x') + family));
	if (parts.size() != 2 || parts[1].text != family) {
		return u"family emoji cut"_q;
	}
	const auto comment = TextWithEntities::Simple(u"周末出游"_q);
	const auto paid = Prepare({
		MergePhoto(1, u"周末出游\n上海\n\n北京"_q),
		MergePhoto(1), MergePhoto(1),
	}, 10, 3, comment);
	if (paid.parts.size() != 3 || paid.paidMessages() != 3
		|| paid.parts[0].text != comment || paid.parts[1].text.text != u"上海"_q
		|| paid.parts[2].text.text != u"北京"_q) {
		return u"comment priority or paid count changed"_q;
	}
	return {};
}

[[nodiscard]] QString CheckMergeVolumes() {
	using namespace Api::AlbumMerge;
	using Kind = Api::MergeAlbumKind;
	for (const auto count : { 101, 300, 1000 }) {
		auto input = std::vector<Item>();
		const auto unique = (count == 300) ? 220 : count;
		for (auto i = 0; i < count; ++i) {
			auto &photo = input.emplace_back(MergePhoto((i % unique) + 1));
			photo.peer = 1 + i / 100;
			photo.message = 1 + i % 100;
		}
		const auto plan = Prepare(input, 10, 1024);
		if (plan.media != unique || plan.duplicates != count - unique
			|| int(plan.parts.size()) != (unique + 9) / 10
			|| int(plan.sources.size()) != count
			|| plan.paidMessages() != unique) {
			return u"large selection had incorrect counts"_q;
		}
		for (auto target = 0; target != 2; ++target) {
			auto delivery = Delivery(int(plan.parts.size()));
			auto position = 0;
			for (auto g = 0; g < int(plan.parts.size()); ++g) {
				if (delivery.next(plan) != g
					|| int(plan.parts[g].media.size()) != std::min(10, unique - position)) {
					return u"incorrect outbound album size or order"_q;
				}
				for (const auto i : plan.parts[g].media) {
					if (i != position || input[i].photoId != uint64(position + 1)) {
						return u"lost or repeated media in large selection"_q;
					}
					++position;
				}
				delivery.complete(g, Outcome::Sent, 0, 0);
			}
			if (!delivery.ready() || position != unique || delivery.next(plan) >= 0) {
				return u"target incomplete or sent twice"_q;
			}
		}
	}
	auto items = std::vector<Item>();
	for (auto i = 0; i < 991; ++i) {
		items.push_back({
			.kind = Kind::PhotoVideo,
			.documentId = 1,
			.message = i + 1,
			.source = (i < 990) ? i - i % 10 : -1,
		});
	}
	for (auto i = 1; i <= 9; ++i) {
		items.push_back(MergePhoto(i));
	}
	const auto many = Prepare(items, 10, 1024);
	if (many.parts.size() != 1 || many.sources.size() != 1000
		|| many.duplicates != 990 || many.paidMessages() != 10
		|| many.parts[0].media != std::vector<int>{
			0, 991, 992, 993, 994, 995, 996, 997, 998, 999 }) {
		return u"991 video copies and 9 photos should fill one album"_q;
	}
	items.erase(items.begin() + 2, items.begin() + 991);
	const auto single = Prepare(items, 10, 1024);
	items.front().documentId = 2;
	const auto two = Prepare(items, 10, 1024);
	if (single.parts.size() != 1 || single.paidMessages() != 10
		|| two.parts.size() != 2 || two.paidMessages() != 11) {
		return u"slow mode or payment count used the raw selection"_q;
	}
	return {};
}

[[nodiscard]] QString CheckMergeDelivery() {
	using namespace Api::AlbumMerge;
	auto targets = std::vector<Target>();
	if (!AddTarget(targets, { 1 }) || !AddTarget(targets, { 2, 1 })
		|| !AddTarget(targets, { 2, 2 }) || AddTarget(targets, { 2, 1 })
		|| targets.size() != 3 || !AddTarget(targets, { 2, 1, 1 })) {
		return u"thread destinations collapsed or repeated"_q;
	}
	auto input = std::vector<Item>();
	for (auto i = 1; i <= 20; ++i) {
		input.push_back(MergePhoto(i));
	}
	const auto plan = Prepare(input, 10, 1024);
	auto li = Delivery(2);
	auto wang = Delivery(2);
	for (auto i = 0; i != 2; ++i) {
		if (li.next(plan) != i || li.next(plan) >= 0 || wang.next(plan) != i) {
			return u"overlapping album dispatch"_q;
		}
		li.complete(i, Outcome::Sent, 0, 0);
		wang.complete(i, i ? Outcome::Failed : Outcome::Sent, 0, 0);
	}
	const auto first = li.progress(plan);
	const auto partial = wang.progress(plan);
	if (first.sent != 20 || first.failed || first.completed != 2
		|| partial.sent != 10 || partial.failed != 10 || partial.completed != 2) {
		return u"merge progress mixed destinations or counted groups as messages"_q;
	}
	if (!li.ready() || wang.ready() || li.retry() || li.next(plan) >= 0
		|| wang.next(plan) >= 0 || !wang.retry() || wang.next(plan) != 1) {
		return u"retry target or cleanup gate incorrect"_q;
	}
	const auto resumed = wang.progress(plan);
	if (resumed.sent != 10 || resumed.failed || resumed.completed != 1
		|| resumed.group != 2 || resumed.groups != 2) {
		return u"merge progress lost confirmed messages on retry"_q;
	}
	wang.complete(1, Outcome::Sent, 0, 0);
	if (!wang.ready() || wang.next(plan) >= 0) {
		return u"partial delivery did not recover"_q;
	}
	const auto retry = Prepare({
		MergePhoto(1, u"照片\n\n"_q + QString(4096, u'a') + u"\n\n说明"_q),
		MergePhoto(2), MergePhoto(1, u"暑假旅行"_q, 2), MergePhoto(2, {}, 2),
	}, 10, 2, TextWithEntities::Simple(u"评论"_q));
	if (retry.parts.size() != 5 || retry.parts[4].text.text != u"暑假旅行"_q) {
		return u"missing comment, overflow or trailing message"_q;
	}
	auto blocked = Delivery(5);
	for (const auto i : { 0, 1, 4 }) {
		if (blocked.next(retry) != i) {
			return u"failed album did not hold back its own overflow"_q;
		}
		blocked.complete(i, i == 1 ? Outcome::Failed : Outcome::Sent, 0, 0);
	}
	if (blocked.next(retry) >= 0 || blocked.ready() || !blocked.retry()) {
		return u"failed album did not wait for retry"_q;
	}
	for (const auto i : { 1, 2, 3 }) {
		if (blocked.next(retry) != i) {
			return u"retry did not send the album before its overflow"_q;
		}
		const auto status = blocked.progress(retry);
		if (status.group != 1 || status.sendingText != (i > 1)) {
			return u"merge progress lost the group during text overflow"_q;
		}
		blocked.complete(i, Outcome::Sent, 0, 0);
	}
	const auto mixed = blocked.progress(retry);
	if (mixed.sent != 6 || mixed.sent != retry.paidMessages()
		|| mixed.completed != 5 || mixed.failed || mixed.groups != 1) {
		return u"merge progress miscounted caption overflow or duplicates"_q;
	}
	if (blocked.next(retry) >= 0 || !blocked.ready()) {
		return u"album retry repeated an unrelated message"_q;
	}
	for (const auto missing : { 0, 3, 4 }) {
		auto delivery = Delivery(5);
		for (auto i = 0; i != 5; ++i) {
			if (delivery.next(retry) != i) {
				return u"unexpected text dispatch order"_q;
			}
			delivery.complete(i, i == missing ? Outcome::Failed : Outcome::Sent, 0, 0);
		}
		if (delivery.ready() || !delivery.retry() || delivery.next(retry) != missing) {
			return u"retry did not isolate missing text"_q;
		}
		delivery.complete(missing, Outcome::Sent, 0, 0);
		if (!delivery.ready() || delivery.next(retry) >= 0) {
			return u"already sent parts repeated after text retry"_q;
		}
	}
	return {};
}

[[nodiscard]] QString CheckMergeRecovery() {
	using namespace Api::AlbumMerge;
	if (Recover(true, false, true, false, false) != Recovery::Refresh
		|| Recover(true, false, true, true, false) != Recovery::Copy
		|| Recover(false, true, false, false, false) != Recovery::Copy
		|| Recover(true, false, true, true, true) != Recovery::Stop
		|| Recover(false, false, true, false, false) != Recovery::Stop) {
		return u"recovery path repeated or retried unrelated errors"_q;
	}
	const auto plan = Prepare({ MergePhoto(1), MergePhoto(2) }, 10, 1024);
	for (const auto left : { 0, 1 }) {
		auto delivery = Delivery(1);
		if (delivery.next(plan) != 0) {
			return u"missing primary request"_q;
		}
		delivery.complete(0, Outcome::Sent, 2, left);
		if (delivery.copies != 2 || delivery.remaining != left
			|| delivery.ready() != !left || delivery.retry() || delivery.next(plan) >= 0) {
			return u"temporary cleanup error repeated a confirmed album"_q;
		}
	}
	auto silent = Delivery(1);
	if (silent.next(plan) != 0) {
		return u"missing request before silent failure"_q;
	}
	silent.complete(0, Outcome::Silent, 1, 1);
	if (silent.progress(plan).sent || silent.progress(plan).completed
		|| silent.ready() || silent.retry() || silent.next(plan) >= 0
		|| silent.remaining != 1) {
		return u"silent failure retried or lost a temporary copy"_q;
	}
	auto unknown = Delivery(1);
	if (unknown.next(plan) != 0) {
		return u"missing initial request"_q;
	}
	unknown.complete(0, Outcome::Unknown, 0, 0);
	if (unknown.progress(plan).sent || unknown.progress(plan).completed) {
		return u"merge progress counted an unconfirmed delivery"_q;
	}
	if (unknown.ready() || unknown.next(plan) >= 0
		|| !unknown.retry() || unknown.next(plan) != 0) {
		return u"unknown outcome retried without confirmation"_q;
	}
	unknown.complete(0, Outcome::Sent, 0, 0);
	if (unknown.ready() || unknown.next(plan) >= 0) {
		return u"uncertain original must remain protected after manual resend"_q;
	}
	return {};
}

[[nodiscard]] std::vector<Check> Checks() {
	return {
		{ "merge.captions", CheckMergedCaptions },
		{ "merge.links", CheckMergedLinks },
		{ "merge.media", CheckMergedMedia },
		{ "merge.packing", CheckMergePacking },
		{ "merge.limits", CheckMergeLimits },
		{ "merge.volumes", CheckMergeVolumes },
		{ "merge.delivery", CheckMergeDelivery },
		{ "merge.recovery", CheckMergeRecovery },
		{ "entities.known-bare-domain", CheckKnownBareDomain },
		{ "entities.cyrillic-domain", CheckCyrillicDomain },
		{ "entities.unknown-bare-suffix", CheckUnknownBareSuffix },
		{ "entities.explicit-protocol", CheckExplicitProtocol },
		{ "entities.after-supplementary", CheckAfterSupplementary },
		{ "accents.precomposed", CheckPrecomposedAccents },
		{ "accents.cyrillic", CheckCyrillicAccents },
		{ "accents.combining-marks", CheckCombiningMarks },
		{ "accents.unmapped", CheckUnmappedCharacters },
		{ "search.normalization", CheckSearchNormalization },
		{ "field.left-edge", CheckLeftEdgeInsertion },
		{ "field.right-edge", CheckRightEdgeInsertion },
		{ "field.inside-tag", CheckInsertionInsideTag },
		{ "field.mime-tags", CheckMimeTags },
		{ "field.incompatible-formatting", CheckIncompatibleFormatting },
		{ "field.unicode-boundaries", CheckUnicodeBoundaries },
		{ "field.undo", CheckFieldUndo },
		{ "field.input-method", CheckInputMethodCommits },
		{ "field.input-method-changes", CheckInputMethodChanges },
		{ "layout.wrapping", CheckWrapping },
		{ "layout.trailing-spaces", CheckTrailingSpaces },
		{ "layout.clipping", CheckClipping },
		{ "layout.elision", CheckElision },
		{ "layout.bidi-runs", CheckBidiRuns },
		{ "layout.selection", CheckSelection },
		{ "layout.negative-controls", CheckNegativeControls },
	};
}

} // namespace

int main(int argc, char *argv[]) {
	qputenv("QT_QPA_PLATFORM", "offscreen");
	auto app = QApplication(argc, argv);
	auto baseIntegration = BaseIntegration(argc, argv);
	base::Integration::Set(&baseIntegration);
	auto uiIntegration = UiIntegration();
	Ui::Integration::Set(&uiIntegration);
	const auto failure = StartOffscreenStyle();
	if (!failure.isEmpty()) {
		std::printf("FAIL setup: %s\n", failure.toUtf8().constData());
		return 2;
	}
	Ui::Emoji::Init();
	auto animations = Ui::Animations::Manager();
	return Test::NamedChecks::Run(Checks());
}

namespace crl {

rpl::producer<> on_main_update_requests() {
	return rpl::never<>();
}

} // namespace crl
