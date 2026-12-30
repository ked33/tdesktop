#pragma once

#include "data/data_document.h"
#include "data/data_photo.h"

struct GameData {
	GameData(not_null<Data::Session*> owner, const GameId &id);

	const not_null<Data::Session*> owner;
	GameId id = 0;
	uint64 accessHash = 0;
	QString shortName;
	QString title;
	QString description;
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
};
