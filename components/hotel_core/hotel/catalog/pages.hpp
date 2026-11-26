// Showing the catalog: its index (RequestCatalogMode) and its pages (RequestCatalogPage), each after a round trip to Redis, where
// scripts/load_catalog.py has put them; and what the client asks for alongside, the gift wrappings and the bulk discount.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// CatalogMode, then the pages the user sees (CatalogPagesList), as Arcturus's RequestCatalogModeEvent. When Redis cannot be reached,
// an index with no pages.
bool on_catalog_mode(Hotel& h, Connection& c, Reader& r);
// The page, as RequestCatalogPageEvent: nothing when there is no such page, it is disabled, or the user's rank is below it.
bool on_catalog_page(Hotel& h, Connection& c, Reader& r);
bool on_gift_configuration(Hotel& h, Connection& c, Reader& r);
bool on_discount(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
