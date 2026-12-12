// l10ndump prints the user-facing strings of the bridge connectors (for translating them in the app)
package main

import (
	"encoding/json"
	"os"

	"go.mau.fi/util/l10n"

	_ "go.mau.fi/mautrix-meta/pkg/connector"
	_ "go.mau.fi/mautrix-meta/pkg/igconnector"
	_ "go.mau.fi/mautrix-whatsapp/pkg/connector"
	_ "maunium.net/go/mautrix/bridgev2"
)

func main() {
	enc := json.NewEncoder(os.Stdout)
	enc.SetIndent("", " ")
	_ = enc.Encode(l10n.CatalogAll())
}
