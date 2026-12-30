/* -*- Mode: C; tab-width: 8; indent-tabs-mode: t; c-basic-offset: 8 -*- */

/*
 *  File-Roller
 *
 *  Copyright (C) 2026 Free Software Foundation, Inc.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef FR_DRAG_CONTENT_H
#define FR_DRAG_CONTENT_H

#include <gtk/gtk.h>

/* A content provider for files that do not exist yet when the drag starts.
 *
 * It offers text/uri-list.  The requests received before the files are ready
 * are kept waiting, and are all answered with the same list when
 * fr_drag_content_set_files() or fr_drag_content_set_error() is called.  */

#define FR_TYPE_DRAG_CONTENT (fr_drag_content_get_type ())
G_DECLARE_FINAL_TYPE (FrDragContent, fr_drag_content, FR, DRAG_CONTENT, GdkContentProvider)

FrDragContent *  fr_drag_content_new         (void);
gboolean         fr_drag_content_is_pending  (FrDragContent  *self);

/**
 * fr_drag_content_set_files:
 * @files: (element-type GFile)
 */
void             fr_drag_content_set_files   (FrDragContent  *self,
					      GList          *files);
void             fr_drag_content_set_error   (FrDragContent  *self,
					      const GError   *error);

/**
 * fr_get_extracted_file:
 * @directory: the directory the archive was extracted to.
 * @archive_path: path of the file inside the archive.
 *
 * Returns: (transfer full) (nullable): the extracted file, or %NULL if it does
 * not exist or if its path leads outside of @directory.
 */
GFile *          fr_get_extracted_file       (GFile          *directory,
					      const char     *archive_path);

#endif /* FR_DRAG_CONTENT_H */
