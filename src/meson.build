ebook_reader_sources = [
  'main.c',
  'ebook-reader-application.c',
  'ebook-reader-window.c',
]

ebook_reader_deps = [
  dependency('gtk4'),
  dependency('libadwaita-1', version: '>= 1.4'),
  dependency('glib-2.0', version: '>= 2.72.0'),
  dependency('libarchive', required: true),
  dependency('libxml-2.0', required: true)
]

ebook_reader_sources += gnome.compile_resources('ebook-reader-resources',
  'ebook-reader.gresource.xml',
  c_name: 'ebook_reader'
)

executable('ebook-reader', ebook_reader_sources,
  dependencies: ebook_reader_deps,
       install: true,
)
