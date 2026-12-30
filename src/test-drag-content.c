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
#include <unistd.h>
#include <glib/gstdio.h>
#include "fr-drag-content.h"


typedef struct {
	GOutputStream *stream;
	gboolean       done;
	GError        *error;
} Request;


static void
request_ready_cb (GObject      *source_object,
		  GAsyncResult *result,
		  gpointer      user_data)
{
	Request *request = user_data;

	gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (source_object), result, &request->error);
	request->done = TRUE;
}


static void
request_start (Request       *request,
	       FrDragContent *content,
	       const char    *mime_type)
{
	request->stream = g_memory_output_stream_new_resizable ();
	request->done = FALSE;
	request->error = NULL;
	gdk_content_provider_write_mime_type_async (GDK_CONTENT_PROVIDER (content),
						    mime_type,
						    request->stream,
						    G_PRIORITY_DEFAULT,
						    NULL,
						    request_ready_cb,
						    request);
}


static void
request_wait (Request *request)
{
	while (! request->done)
		g_main_context_iteration (NULL, TRUE);
}


static void
request_assert_content (Request    *request,
			const char *expected)
{
	GMemoryOutputStream *stream = G_MEMORY_OUTPUT_STREAM (request->stream);
	g_autofree char     *content = NULL;

	request_wait (request);
	g_assert_no_error (request->error);
	content = g_strndup (g_memory_output_stream_get_data (stream), g_memory_output_stream_get_data_size (stream));
	g_assert_cmpstr (content, ==, expected);
	g_clear_object (&request->stream);
}


static void
test_requests_wait_for_files (void)
{
	g_autoptr (FrDragContent) content = fr_drag_content_new ();
	Request  requests[3];
	GList   *files = NULL;
	const char *expected = "file:///tmp/a%20b\r\n"
			       "file:///tmp/%23%25\r\n"
			       "file:///tmp/%C3%A8%E6%97%A5\r\n";

	request_start (&requests[0], content, "text/uri-list");
	request_start (&requests[1], content, "text/uri-list");
	while (g_main_context_iteration (NULL, FALSE))
		/* void */;
	g_assert_true (fr_drag_content_is_pending (content));
	g_assert_false (requests[0].done);
	g_assert_false (requests[1].done);

	files = g_list_append (files, g_file_new_for_path ("/tmp/a b"));
	files = g_list_append (files, g_file_new_for_path ("/tmp/#%"));
	files = g_list_append (files, g_file_new_for_path ("/tmp/è日"));
	fr_drag_content_set_files (content, files);
	g_assert_false (fr_drag_content_is_pending (content));

	/* a request received later gets the same files */
	request_start (&requests[2], content, "text/uri-list");

	for (guint i = 0; i < G_N_ELEMENTS (requests); i++)
		request_assert_content (&requests[i], expected);

	g_list_free_full (files, g_object_unref);
}


static void
test_error (void)
{
	g_autoptr (FrDragContent) content = fr_drag_content_new ();
	g_autoptr (GError) error = g_error_new_literal (G_IO_ERROR, G_IO_ERROR_CANCELLED, "Cancelled");
	Request requests[2];

	request_start (&requests[0], content, "text/uri-list");
	fr_drag_content_set_error (content, error);
	request_start (&requests[1], content, "text/uri-list");

	for (guint i = 0; i < G_N_ELEMENTS (requests); i++) {
		request_wait (&requests[i]);
		g_assert_error (requests[i].error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
		g_assert_cmpuint (g_memory_output_stream_get_data_size (G_MEMORY_OUTPUT_STREAM (requests[i].stream)), ==, 0);
		g_clear_error (&requests[i].error);
		g_clear_object (&requests[i].stream);
	}
}


static void
assert_extracted_file (GFile      *directory,
		       const char *archive_path,
		       const char *expected)
{
	g_autoptr (GFile) file = fr_get_extracted_file (directory, archive_path);

	if (expected == NULL) {
		g_assert_null (file);
	}
	else {
		g_autofree char *relative_path = NULL;

		g_assert_nonnull (file);
		relative_path = g_file_get_relative_path (directory, file);
		g_assert_cmpstr (relative_path, ==, expected);
	}
}


static void
test_extracted_file (void)
{
	g_autofree char   *path = g_dir_make_tmp ("test-drag-content-XXXXXX", NULL);
	g_autofree char   *subdir = g_build_filename (path, "root", "dir", NULL);
	g_autofree char   *root = g_build_filename (path, "root", NULL);
	g_autofree char   *file = g_build_filename (subdir, "file", NULL);
	g_autofree char   *outside = g_build_filename (path, "outside", NULL);
	g_autofree char   *link = g_build_filename (root, "link", NULL);
	g_autoptr (GFile)  directory = g_file_new_for_path (root);

	g_assert_cmpint (g_mkdir_with_parents (subdir, 0700), ==, 0);
	g_assert_true (g_file_set_contents (file, "", 0, NULL));
	g_assert_true (g_file_set_contents (outside, "", 0, NULL));
	g_assert_cmpint (symlink ("..", link), ==, 0);

	assert_extracted_file (directory, "/dir/file", "dir/file");
	assert_extracted_file (directory, "/dir/", "dir");
	assert_extracted_file (directory, "/./dir//file", "dir/file");
	assert_extracted_file (directory, "/link", "link");

	assert_extracted_file (directory, "/", NULL);
	assert_extracted_file (directory, "/missing", NULL);
	assert_extracted_file (directory, "/../outside", NULL);
	assert_extracted_file (directory, "/dir/../../outside", NULL);
	assert_extracted_file (directory, "/link/outside", NULL);

	g_assert_cmpint (g_unlink (link), ==, 0);
	g_assert_cmpint (g_unlink (outside), ==, 0);
	g_assert_cmpint (g_unlink (file), ==, 0);
	g_assert_cmpint (g_rmdir (subdir), ==, 0);
	g_assert_cmpint (g_rmdir (root), ==, 0);
	g_assert_cmpint (g_rmdir (path), ==, 0);
}


int
main (int   argc,
      char *argv[])
{
	g_test_init (&argc, &argv, NULL);

	g_test_add_func ("/drag-content/requests-wait-for-files", test_requests_wait_for_files);
	g_test_add_func ("/drag-content/error", test_error);
	g_test_add_func ("/drag-content/extracted-file", test_extracted_file);

	return g_test_run ();
}
