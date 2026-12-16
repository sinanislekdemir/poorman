#include "scanner.h"
#include "dbmanager.h"
#include "thumbnailqueue.h"
#include <QDebug>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QSet>
#include <QSqlQuery>
#include <QtWidgets>

Scanner::Scanner(QObject *parent, QString db_path) : QThread(parent) {
	this->f_running = false;
	this->parent = parent;
	this->db_path = db_path;
	catalog_id = -1;
	with_thumbs = true;
	sync_mode = false;
	added_count = 0;
	updated_count = 0;
	removed_count = 0;
	scan_completed = false;
	thumb_queue = nullptr;
}

void Scanner::setCatalogName(QString cname) { this->catalog_name = cname; }

void Scanner::setPath(QString path) { this->scan_path = path; }

bool Scanner::running() { return this->f_running; }

void Scanner::setCatalogId(int id) { catalog_id = id; }

void Scanner::withThumbs(bool state) { with_thumbs = state; }

void Scanner::setThumbnailQueue(ThumbnailQueue *queue) { thumb_queue = queue; }

void Scanner::setSyncMode(bool state) { sync_mode = state; }

bool Scanner::syncMode() const { return sync_mode; }

bool Scanner::lastScanCompleted() const { return scan_completed; }

int Scanner::lastAdded() const { return added_count; }

int Scanner::lastUpdated() const { return updated_count; }

int Scanner::lastRemoved() const { return removed_count; }

bool Scanner::needsThumbnail(const QFileInfo &info) {
	if (info.isDir())
		return false;

	QMimeDatabase mimeDb;
	QMimeType mimeType = mimeDb.mimeTypeForFile(info.filePath());
	QString mime = mimeType.name();

	return mime.startsWith("image/") || mime.startsWith("video/") || mime == "application/pdf";
}

void Scanner::run() {
	this->f_running = true;
	added_count = 0;
	updated_count = 0;
	removed_count = 0;
	scan_completed = false;
	QDir dir(this->scan_path);
	if (!dir.exists()) {
		emit scanError(tr("Directory does not exist: %1").arg(this->scan_path));
		this->stop();
		return;
	}
	qDebug() << "Into process directory";
	qDebug() << this->scan_path;
	this->processDirectory(this->scan_path);
	this->stop();
}

void Scanner::processDirectory(QString path) {
	QString connectionName = QString("scanner_%1").arg((quintptr)QThread::currentThreadId());
	DBManager *db = new DBManager(db_path, connectionName);
	int current_catalog_id = catalog_id;
	if (current_catalog_id == -1) {
		current_catalog_id = db->createCatalog(catalog_name, path, "");
		qDebug() << "Created catalog with ID:" << current_catalog_id;
	}
	if (current_catalog_id == -1) {
		qDebug() << "ERROR: catalog_id is still -1 after createCatalog!";
		delete db;
		emit setProgressFilename("finished");
		return;
	}

	const QString root_path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
	QHash<QString, DirEntry> existing_entries;
	QHash<QString, int> path_to_id;
	QSqlQuery entries = db->fetchCatalogEntries(current_catalog_id);
	while (entries.next()) {
		DirEntry entry;
		entry.id = entries.value("ids").toInt();
		entry.directory = entries.value("directory").toString();
		entry.full_path = entries.value("full_path").toString();
		entry.name = entries.value("name").toString();
		entry.filesize = entries.value("filesize").toLongLong();
		entry.is_directory = entries.value("is_directory").toInt() == 1;
		entry.catalog_id = entries.value("catalog_id").toInt();
		entry.parent_id = entries.value("parent_id").toInt();
		const QString clean_path = QDir::cleanPath(entry.full_path);
		existing_entries.insert(clean_path, entry);
		path_to_id.insert(clean_path, entry.id);
	}

	QSet<QString> seen_paths;
	if (sync_mode) {
		// Keep legacy root entries (full_path == catalog root) during pruning.
		seen_paths.insert(root_path);
	}

	QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		QString filename = it.next();
		QFileInfo info(filename);

		QString basename = info.fileName();
		if (basename == "." || basename == "..") {
			continue;
		}

		if (info.isDir()) {
			emit setProgressFilename(filename);
		}
		const bool is_dir = info.isDir();
		const QString full_path = QDir::cleanPath(info.absoluteFilePath());
		seen_paths.insert(full_path);

		auto existing_it = existing_entries.find(full_path);
		if (existing_it != existing_entries.end()) {
			DirEntry &entry = existing_it.value();
			const bool same_name = entry.name == info.fileName();
			const bool same_directory = QDir::cleanPath(entry.directory) == QDir::cleanPath(info.absolutePath());
			const bool type_changed = entry.is_directory != is_dir;
			const bool size_changed = !is_dir && entry.filesize != (int64_t)info.size();
			if (!same_name || !same_directory || type_changed || size_changed) {
				const int64_t new_size = (is_dir && !type_changed) ? entry.filesize : (int64_t)info.size();
				const bool clear_thumbnail = size_changed || type_changed;
				db->updateDirEntry(entry.id, info.fileName(), info.absolutePath(), new_size, is_dir, clear_thumbnail);
				entry.name = info.fileName();
				entry.directory = info.absolutePath();
				entry.filesize = new_size;
				entry.is_directory = is_dir;
				updated_count++;
				if (clear_thumbnail && with_thumbs && thumb_queue && needsThumbnail(info)) {
					ThumbnailRequest req;
					req.entry_id = entry.id;
					req.file_path = info.absoluteFilePath();
					req.max_size = 256;
					thumb_queue->addRequest(req);
				}
			}
			path_to_id.insert(full_path, entry.id);
			continue;
		}

		const QString parent_path = QDir::cleanPath(info.absolutePath());
		int parent = -1;
		auto parent_it = path_to_id.constFind(parent_path);
		if (parent_it != path_to_id.constEnd()) {
			parent = parent_it.value();
		} else if (parent_path != root_path) {
			parent = db->findParent(current_catalog_id, info.absolutePath());
		}
		const int64_t new_size = (int64_t)info.size();
		int entry_id = db->createDirEntry(info.fileName(), info.absolutePath(), info.absoluteFilePath(), new_size,
						  QByteArray(), is_dir, parent, current_catalog_id);

		if (entry_id != -1) {
			added_count++;
			path_to_id.insert(full_path, entry_id);
			DirEntry entry;
			entry.id = entry_id;
			entry.directory = info.absolutePath();
			entry.full_path = info.absoluteFilePath();
			entry.name = info.fileName();
			entry.filesize = new_size;
			entry.is_directory = is_dir;
			entry.catalog_id = current_catalog_id;
			entry.parent_id = parent;
			existing_entries.insert(full_path, entry);

			if (with_thumbs && thumb_queue && needsThumbnail(info)) {
				ThumbnailRequest req;
				req.entry_id = entry_id;
				req.file_path = info.absoluteFilePath();
				req.max_size = 256;
				thumb_queue->addRequest(req);
			}
		}
	}

	if (sync_mode) {
		QVector<int> missing_ids;
		for (auto it = existing_entries.constBegin(); it != existing_entries.constEnd(); ++it) {
			if (!seen_paths.contains(it.key())) {
				missing_ids.append(it.value().id);
			}
		}
		if (!missing_ids.isEmpty() && db->deleteFiles(current_catalog_id, missing_ids)) {
			removed_count = missing_ids.size();
		}
	}

	delete db;
	scan_completed = true;
	emit setProgressFilename("finished");
}

void Scanner::stop() { this->f_running = false; }

