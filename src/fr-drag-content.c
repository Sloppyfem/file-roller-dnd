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

#include <config.h>
#include "fr-drag-content.h"
#include "glib-utils.h"


#define URI_LIST_MIME_TYPE "text/uri-list"


struct _FrDragContent
{
	GdkContentProvider  parent_instance;
	GBytes             *uri_list;
	GError             *error;
	GList              *requests;  /* GTask list, the requests waiting for the files. */
};


G_DEFINE_TYPE (FrDragContent, fr_drag_content, GDK_TYPE_CONTENT_PROVIDER)


static void
fr_drag_content_finalize (GObject *object)
{
	FrDragContent *self = FR_DRAG_CONTENT (object);

	/* each request holds a reference to the provider */
	g_assert (self->requests == NULL);

	g_clear_pointer (&self->uri_list, g_bytes_unref);
	g_clear_error (&self->error);

	G_OBJECT_CLASS (fr_drag_content_parent_class)->finalize (object);
}


static GdkContentFormats *
fr_drag_content_ref_formats (GdkContentProvider *provider)
{
	return gdk_content_formats_new ((const char *[]) { URI_LIST_MIME_TYPE }, 1);
}


static void
write_uri_list_ready_cb (GObject      *source_object,
			 GAsyncResult *result,
			 gpointer      user_data)
{
	g_autoptr (GTask) task = user_data;
	GError *error = NULL;

	if (g_output_stream_write_all_finish (G_OUTPUT_STREAM (source_object), result, NULL, &error))
		g_task_return_boolean (task, TRUE);
	else
		g_task_return_error (task, error);
}


/* Takes ownership of @task */
static void
fr_drag_content_answer_request (FrDragContent *self,
				GTask         *task)
{
	gsize         size;
	gconstpointer data;

	if (self->error != NULL) {
		g_task_return_error (task, g_error_copy (self->error));
		g_object_unref (task);
		return;
	}

	data = g_bytes_get_data (self->uri_list, &size);
	g_output_stream_write_all_async (G_OUTPUT_STREAM (g_task_get_task_data (task)),
					 data,
					 size,
					 g_task_get_priority (task),
					 g_task_get_cancellable (task),
					 write_uri_list_ready_cb,
					 task);
}


static void
fr_drag_content_answer_all_requests (FrDragContent *self)
{
	GList *requests;

	requests = g_steal_pointer (&self->requests);
	for (GList *scan = requests; scan; scan = scan->next)
		fr_drag_content_answer_request (self, G_TASK (scan->data));
	g_list_free (requests);
}


static void
fr_drag_content_write_mime_type_async (GdkContentProvider  *provider,
				       const char          *mime_type,
				       GOutputStream       *stream,
				       int                  io_priority,
				       GCancellable        *cancellable,
				       GAsyncReadyCallback  callback,
				       gpointer             user_data)
{
	FrDragContent *self = FR_DRAG_CONTENT (provider);
	GTask         *task;

	task = g_task_new (self, cancellable, callback, user_data);
	g_task_set_source_tag (task, fr_drag_content_write_mime_type_async);
	g_task_set_priority (task, io_priority);
	g_task_set_task_data (task, g_object_ref (stream), g_object_unref);

	if (! g_str_equal (mime_type, URI_LIST_MIME_TYPE)) {
		g_task_return_new_error (task,
					 G_IO_ERROR,
					 G_IO_ERROR_NOT_SUPPORTED,
					 "Cannot provide contents as “%s”",
					 mime_type);
		g_object_unref (task);
		return;
	}

	if (fr_drag_content_is_pending (self))
		self->requests = g_list_append (self->requests, task);
	else
		fr_drag_content_answer_request (self, task);
}


static gboolean
fr_drag_content_write_mime_type_finish (GdkContentProvider  *provider,
					GAsyncResult        *result,
					GError             **error)
{
	g_return_val_if_fail (g_task_is_valid (result, provider), FALSE);

	return g_task_propagate_boolean (G_TASK (result), error);
}


static void
fr_drag_content_class_init (FrDragContentClass *klass)
{
	GObjectClass            *object_class = G_OBJECT_CLASS (klass);
	GdkContentProviderClass *provider_class = GDK_CONTENT_PROVIDER_CLASS (klass);

	object_class->finalize = fr_drag_content_finalize;

	provider_class->ref_formats = fr_drag_content_ref_formats;
	provider_class->write_mime_type_async = fr_drag_content_write_mime_type_async;
	provider_class->write_mime_type_finish = fr_drag_content_write_mime_type_finish;
}


static void
fr_drag_content_init (FrDragContent *self)
{
}


FrDragContent *
fr_drag_content_new (void)
{
	return g_object_new (FR_TYPE_DRAG_CONTENT, NULL);
}


gboolean
fr_drag_content_is_pending (FrDragContent *self)
{
	return (self->uri_list == NULL) && (self->error == NULL);
}


void
fr_drag_content_set_files (FrDragContent *self,
			   GList         *files)
{
	GString *uri_list;

	g_return_if_fail (fr_drag_content_is_pending (self));

	uri_list = g_string_new (NULL);
	for (GList *scan = files; scan; scan = scan->next) {
		g_autofree char *uri = g_file_get_uri (G_FILE (scan->data));

		g_string_append (uri_list, uri);
		g_string_append (uri_list, "\r\n");
	}
	self->uri_list = g_string_free_to_bytes (uri_list);

	fr_drag_content_answer_all_requests (self);
}


void
fr_drag_content_set_error (FrDragContent *self,
			   const GError  *error)
{
	g_return_if_fail (fr_drag_content_is_pending (self));

	self->error = g_error_copy (error);

	fr_drag_content_answer_all_requests (self);
}


GFile *
fr_get_extracted_file (GFile      *directory,
		       const char *archive_path)
{
	const char        *relative_path;
	g_auto (GStrv)     components = NULL;
	g_autoptr (GFile)  file = NULL;

	relative_path = _g_path_get_relative_basename_safe (archive_path, NULL, FALSE);
	if (relative_path == NULL)
		return NULL;

	/* A folder replaced by a symbolic link can lead outside of the
	 * directory, only the last component is allowed to be a link. */

	components = g_strsplit (relative_path, "/", -1);
	for (int i = 0; components[i] != NULL; i++) {
		GFile *child;

		if ((components[i][0] == '\0') || g_str_equal (components[i], "."))
			continue;

		if ((file != NULL)
		    && (g_file_query_file_type (file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != G_FILE_TYPE_DIRECTORY))
		{
			return NULL;
		}

		child = g_file_get_child ((file != NULL) ? file : directory, components[i]);
		g_set_object (&file, child);
		g_object_unref (child);
	}

	if ((file == NULL)
	    || (g_file_query_file_type (file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_UNKNOWN))
	{
		return NULL;
	}

	return g_steal_pointer (&file);
}
