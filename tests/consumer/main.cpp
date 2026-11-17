#include <gyldan/catalog/catalog.h>
int other();

int main() {
    gyldan::files::MemoryFolders folders;
    auto folder = folders.make(gyldan::files::FolderPath::from_native("catalog-consumer"));
    using Traits = gyldan::catalog::CatalogTraits<gyldan::files::MemoryFolder>;
    gyldan::catalog::Catalog<Traits> catalog(folder, {});
    return catalog.scan().databases().empty() ? other() : 1;
}
