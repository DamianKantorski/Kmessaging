package api

import "testing"

func TestWhatIsLookedUp(t *testing.T) {
	for in, want := range map[string]string{"ala.01": "ala.01", " @Ala_K.123 ": "Ala_K.123", "ala": "", "ala.kowalska": "", "a.01": "", "+1 202 555 0143": ""} {
		if got := username(in); got != want {
			t.Errorf("username(%q) = %q, want %q", in, got, want)
		}
	}
	if got := phoneNumber("+1 202-555-0143"); got != "+12025550143" {
		t.Errorf("phoneNumber = %q", got)
	}
}
