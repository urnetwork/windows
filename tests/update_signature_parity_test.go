// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"bytes"
	"crypto/ed25519"
	"crypto/mldsa"
	"crypto/sha512"
	"encoding/base64"
	"encoding/hex"
	"fmt"
	"math/big"
	"math/rand/v2"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

// The helper's own SHA-512, Ed25519 and base64 (Common/UpdateSignature.h), and
// the ML-DSA-87 check it makes through mldsa-native, against Go's standard
// library: crypto/sha512, crypto/ed25519, encoding/base64 and crypto/mldsa.
// app/tools/update-signature-parity.cpp answers the cases.

// One case, as the line the program reads and the answer Go gives.
type updateParityCase struct {
	name string
	line string
	want string
}

func updateParityHex(data []byte) string {
	if len(data) == 0 {
		return "-"
	}
	return hex.EncodeToString(data)
}

// Builds the program over the header and requires every answer to be Go's.
func requireUpdateParity(t *testing.T, cases []updateParityCase) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("update signature parity requires a C++20 compiler: ", err)
	}
	ccompiler, err := exec.LookPath("cc")
	if err != nil {
		t.Fatal("update signature parity requires a C compiler for mldsa-native: ", err)
	}
	app := filepath.Join(RepositoryRoot(t), "app")
	mldsaNative := filepath.Join(app, "third_party", "mldsa-native")
	dir := t.TempDir()
	object := filepath.Join(dir, "urnw_mldsa87.o")
	buildC := exec.Command(ccompiler, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-I", filepath.Join(mldsaNative, "mldsa"),
		"-c", filepath.Join(mldsaNative, "urnw_mldsa87.c"), "-o", object)
	if output, err := buildC.CombinedOutput(); err != nil {
		t.Fatalf("build mldsa-native: %v\n%s", err, output)
	}
	program := filepath.Join(dir, "update-signature-parity")
	build := exec.Command(compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-I"+filepath.Join(app, "src", "Common"), "-I"+mldsaNative,
		filepath.Join(app, "tools", "update-signature-parity.cpp"), object, "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build update signature parity: %v\n%s", err, output)
	}
	var input strings.Builder
	for _, c := range cases {
		input.WriteString(c.line + "\n")
	}
	run := exec.Command(program)
	run.Stdin = strings.NewReader(input.String())
	output, err := run.Output()
	if err != nil {
		t.Fatalf("run update signature parity: %v", err)
	}
	// The program writes text, and on Windows the C runtime ends its lines with \r\n.
	answers := strings.Split(strings.TrimSuffix(strings.ReplaceAll(string(output), "\r\n", "\n"), "\n"), "\n")
	if len(answers) != len(cases) {
		t.Fatalf("%d answers for %d cases", len(answers), len(cases))
	}
	failures := 0
	for i, c := range cases {
		if answers[i] != c.want {
			failures += 1
			if failures <= 10 {
				t.Errorf("%s: %.2000s answers %s, Go %s", c.name, c.line, answers[i], c.want)
			}
		}
	}
	if 10 < failures {
		t.Errorf("%d of %d cases differ", failures, len(cases))
	}
}

// A seeded generator, so a failure repeats: rerun with the logged seed.
func updateParityRand(t *testing.T) *rand.ChaCha8 {
	t.Helper()
	seed := [32]byte{}
	for i := range seed {
		seed[i] = byte(rand.IntN(256))
	}
	t.Logf("seed %x", seed)
	return rand.NewChaCha8(seed)
}

func updateParityBytes(source *rand.ChaCha8, count int) []byte {
	data := make([]byte, count)
	source.Read(data)
	return data
}

func TestUpdateSignatureSha512MatchesGo(t *testing.T) {
	t.Parallel()
	source := updateParityRand(t)
	messages := [][]byte{[]byte("abc"), bytes.Repeat([]byte{0}, 4096), bytes.Repeat([]byte{0xff}, 4096)}
	// every length through three blocks, so each padding boundary is crossed
	for size := range 3*sha512.BlockSize + 2 {
		messages = append(messages, updateParityBytes(source, size))
	}
	for range 100 {
		messages = append(messages, updateParityBytes(source, int(source.Uint64()%(64*1024))))
	}
	cases := []updateParityCase{}
	for _, message := range messages {
		sum := sha512.Sum512(message)
		cases = append(cases, updateParityCase{
			name: fmt.Sprintf("%d bytes", len(message)),
			line: "sha512 " + updateParityHex(message),
			want: hex.EncodeToString(sum[:]),
		})
	}
	requireUpdateParity(t, cases)
}

func TestUpdateSignatureEd25519MatchesGo(t *testing.T) {
	t.Parallel()
	source := updateParityRand(t)
	p := new(big.Int).Sub(new(big.Int).Lsh(big.NewInt(1), 255), big.NewInt(19))
	order, _ := new(big.Int).SetString("7237005577332262213973186563042994240857116359379907606001950938285454250989", 10)
	littleEndian := func(value *big.Int) []byte {
		encoded := value.FillBytes(make([]byte, 32))
		slices.Reverse(encoded)
		return encoded
	}
	// The header refuses two encodings of a key that Go takes: y >= p, and
	// x = 0 (y = 1 or p-1) with the sign bit set. RFC 8032 5.1.3 refuses both.
	canonical := func(key []byte) bool {
		y := bytes.Clone(key)
		sign := y[31] >> 7
		y[31] &= 0x7f
		slices.Reverse(y)
		value := new(big.Int).SetBytes(y)
		zeroX := value.Cmp(big.NewInt(1)) == 0 || value.Cmp(new(big.Int).Sub(p, big.NewInt(1))) == 0
		return value.Cmp(p) < 0 && !(zeroX && sign == 1)
	}
	cases := []updateParityCase{}
	accepted := 0
	add := func(name string, key []byte, signature []byte, message []byte) {
		want := "0"
		if canonical(key) && ed25519.Verify(key, message, signature) {
			want = "1"
			accepted += 1
		}
		cases = append(cases, updateParityCase{
			name: name,
			line: "verify " + updateParityHex(key) + " " + updateParityHex(signature) + " " + updateParityHex(message),
			want: want,
		})
	}
	signatureOf := func(r []byte, s *big.Int) []byte {
		return append(bytes.Clone(r), littleEndian(s)...)
	}
	scalarOf := func(signature []byte) *big.Int {
		s := bytes.Clone(signature[32:])
		slices.Reverse(s)
		return new(big.Int).SetBytes(s)
	}

	// RFC 8032 7.1, tests 1, 2, 3 and SHA(abc): seed, key, message, signature
	for _, vector := range [][4]string{
		{"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
			"e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
		{"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
			"92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
		{"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
			"6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
		{"833fe62409237b9d62ec77587520911e9a759cec1d19755b7da901b96dca3d42", "ec172b93ad5e563bf4932c70e1245034c35467ef2efd4d64ebf819683467e2bf",
			"ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f",
			"dc2a4459e7369633a52b1bf277839a00201009a3efbf3ecb69bea2186c26b58909351fc9ac90b3ecfdfbc7c66431e0303dca179c138ac17ad9bef1177331a704"},
	} {
		parts := [4][]byte{}
		for i, text := range vector {
			decoded, err := hex.DecodeString(text)
			if err != nil {
				t.Fatal(err)
			}
			parts[i] = decoded
		}
		private := ed25519.NewKeyFromSeed(parts[0])
		if !bytes.Equal(private[32:], parts[1]) || !bytes.Equal(ed25519.Sign(private, parts[2]), parts[3]) {
			t.Fatalf("the RFC 8032 vector of key %x is not Go's", parts[1])
		}
		add("RFC 8032", parts[1], parts[3], parts[2])
	}
	if accepted != 4 {
		t.Fatalf("Go accepts %d of the 4 RFC 8032 vectors", accepted)
	}

	// random keys and messages: the signature, and one changed bit in each part
	for i := range 250 {
		private := ed25519.NewKeyFromSeed(updateParityBytes(source, 32))
		key := []byte(private[32:])
		message := updateParityBytes(source, i+int(source.Uint64()%4))
		signature := ed25519.Sign(private, message)
		add("a valid signature", key, signature, message)
		flip := func(data []byte) []byte {
			changed := bytes.Clone(data)
			bit := source.Uint64() % uint64(8*len(changed))
			changed[bit/8] ^= 1 << (bit % 8)
			return changed
		}
		add("a changed signature bit", key, flip(signature), message)
		add("a changed key bit", flip(key), signature, message)
		if 0 < len(message) {
			add("a changed message bit", key, signature, flip(message))
		}
		add("random bytes", updateParityBytes(source, 32), updateParityBytes(source, 64), message)
		// S + L passes the curve equation, and only S < L refuses it
		if malleated := new(big.Int).Add(scalarOf(signature), order); malleated.BitLen() <= 256 {
			add("S + L", key, signatureOf(signature[:32], malleated), message)
		}
		for _, s := range []*big.Int{new(big.Int), big.NewInt(1), new(big.Int).Sub(order, big.NewInt(1)), order, new(big.Int).Add(order, big.NewInt(1)),
			new(big.Int).Sub(new(big.Int).Lsh(big.NewInt(1), 256), big.NewInt(1))} {
			if i < 10 {
				add("an edge S", key, signatureOf(signature[:32], s), message)
			}
		}
	}

	// the small-order points, in canonical and non-canonical encodings, as key
	// and as R: the cofactorless equation holds for some messages and not for
	// others, which any error in the arithmetic changes
	smallOrderYs := []*big.Int{new(big.Int), big.NewInt(1), new(big.Int).Sub(p, big.NewInt(1)), p, new(big.Int).Add(p, big.NewInt(1))}
	for _, text := range []string{
		"05fc536d880238b13933c6d305acdfd5f098eff289f4c345b027b2c28f95e826",
		"7a03ac9277fdc74ec6cc392cfa53202a0f67100d760b3cba4fd84d3d706a17c7",
	} {
		y, _ := new(big.Int).SetString(text, 16)
		smallOrderYs = append(smallOrderYs, y)
	}
	points := [][]byte{}
	for _, y := range smallOrderYs {
		for _, sign := range []byte{0, 0x80} {
			point := littleEndian(y)
			point[31] |= sign
			points = append(points, point)
		}
	}
	before := accepted
	for _, key := range points {
		for _, r := range points {
			for message := range 6 {
				add("small order", key, signatureOf(r, new(big.Int)), []byte{byte(message)})
			}
		}
	}
	if accepted == before {
		t.Fatal("no small-order case satisfies the equation, so these cases cover nothing")
	}
	// encodings that are no point, and the edges of the field
	for _, y := range []*big.Int{big.NewInt(2), big.NewInt(3), new(big.Int).Sub(p, big.NewInt(2)), new(big.Int).Add(p, big.NewInt(2)), new(big.Int).Sub(new(big.Int).Lsh(big.NewInt(1), 255), big.NewInt(1))} {
		for _, sign := range []byte{0, 0x80} {
			key := littleEndian(y)
			key[31] |= sign
			add("an edge key", key, signatureOf(points[2], new(big.Int)), []byte("edge"))
		}
	}
	t.Logf("%d cases, %d accepted", len(cases), accepted)
	requireUpdateParity(t, cases)
}

// A key is a point exactly when RFC 8032 5.1.3 decodes it. Go does not say
// which keys it decodes, and a signature under a key that is no point fails
// either way, so this compares with the RFC's rule over math/big: x^2 =
// (y^2 - 1) / (d y^2 + 1) is a square.
func TestUpdateSignatureDecodesOnlyPoints(t *testing.T) {
	t.Parallel()
	source := updateParityRand(t)
	one := big.NewInt(1)
	p := new(big.Int).Sub(new(big.Int).Lsh(one, 255), big.NewInt(19))
	d := new(big.Int).Mul(big.NewInt(-121665), new(big.Int).ModInverse(big.NewInt(121666), p))
	cases := []updateParityCase{}
	pointCount := 0
	add := func(key []byte) {
		y := bytes.Clone(key)
		sign := y[31] >> 7
		y[31] &= 0x7f
		slices.Reverse(y)
		value := new(big.Int).SetBytes(y)
		want := "0"
		if value.Cmp(p) < 0 {
			square := new(big.Int).Mul(value, value)
			denominator := new(big.Int).Mul(d, square)
			x2 := new(big.Int).Mul(new(big.Int).Sub(square, one), new(big.Int).ModInverse(denominator.Add(denominator, one).Mod(denominator, p), p))
			x2.Mod(x2, p)
			if big.Jacobi(x2, p) == 1 || x2.Sign() == 0 && sign == 0 {
				want = "1"
				pointCount += 1
			}
		}
		cases = append(cases, updateParityCase{name: "a key", line: "point " + updateParityHex(key), want: want})
	}
	for range 1000 {
		add(updateParityBytes(source, 32))
		add(ed25519.NewKeyFromSeed(updateParityBytes(source, 32))[32:])
	}
	// y around 0 and around p, with either sign bit
	for offset := int64(-40); offset <= 40; offset += 1 {
		for _, base := range []*big.Int{new(big.Int), p} {
			y := new(big.Int).Add(base, big.NewInt(offset))
			if y.Sign() < 0 || 255 < y.BitLen() {
				continue
			}
			key := y.FillBytes(make([]byte, 32))
			slices.Reverse(key)
			add(key)
			key = bytes.Clone(key)
			key[31] |= 0x80
			add(key)
		}
	}
	if pointCount < 1000 || len(cases)-pointCount < 400 {
		t.Fatalf("%d points of %d keys are too few of one kind", pointCount, len(cases))
	}
	requireUpdateParity(t, cases)
}

func TestUpdateSignatureMlDsa87MatchesGo(t *testing.T) {
	t.Parallel()
	source := updateParityRand(t)
	cases := []updateParityCase{}
	accepted := 0
	for i := range 40 {
		private, err := mldsa.NewPrivateKey(mldsa.MLDSA87(), updateParityBytes(source, mldsa.PrivateKeySize))
		if err != nil {
			t.Fatal(err)
		}
		key := private.PublicKey().Bytes()
		add := func(name string, key []byte, signature []byte, message []byte, context []byte) {
			want := "0"
			public, err := mldsa.NewPublicKey(mldsa.MLDSA87(), key)
			if err == nil && mldsa.Verify(public, message, signature, &mldsa.Options{Context: string(context)}) == nil {
				want = "1"
				accepted += 1
			}
			cases = append(cases, updateParityCase{
				name: name,
				line: "mldsa87 " + updateParityHex(key) + " " + updateParityHex(signature) + " " + updateParityHex(message) + " " + updateParityHex(context),
				want: want,
			})
		}
		flip := func(data []byte, start int, end int) []byte {
			changed := bytes.Clone(data)
			bit := 8*start + int(source.Uint64()%uint64(8*(end-start)))
			changed[bit/8] ^= 1 << (bit % 8)
			return changed
		}
		message := updateParityBytes(source, i*7)
		// the context of a release, then each length a context may have
		context := []byte("urnetwork-release-1")
		if i%2 == 1 {
			context = updateParityBytes(source, []int{0, 1, 254, 255}[i/2%4])
		}
		signature, err := private.Sign(nil, message, &mldsa.Options{Context: string(context)})
		if err != nil {
			t.Fatal(err)
		}
		add("a valid signature", key, signature, message, context)
		// the challenge, the response and the hint are each checked apart
		const challengeSize, hintSize = 64, 8 + 75
		add("a changed challenge", key, flip(signature, 0, challengeSize), message, context)
		add("a changed response", key, flip(signature, challengeSize, len(signature)-hintSize), message, context)
		add("a changed hint", key, flip(signature, len(signature)-hintSize, len(signature)), message, context)
		add("a changed key", flip(key, 0, len(key)), signature, message, context)
		add("another message", key, signature, append(bytes.Clone(message), 0), context)
		add("another context", key, signature, message, append(bytes.Clone(context), 0))
		add("no context", key, signature, message, nil)
		add("a short signature", key, signature[:len(signature)-1], message, context)
		add("a long signature", key, append(bytes.Clone(signature), 0), message, context)
		add("a short key", key[:len(key)-1], signature, message, context)
		add("random bytes", key, updateParityBytes(source, len(signature)), message, context)
		add("zero bytes", key, make([]byte, len(signature)), message, context)
		add("full bytes", key, bytes.Repeat([]byte{0xff}, len(signature)), message, context)
	}
	if accepted < 40 {
		t.Fatalf("Go accepts %d of its 40 signatures", accepted)
	}
	requireUpdateParity(t, cases)
}

func TestUpdateSignatureBase64MatchesGo(t *testing.T) {
	t.Parallel()
	source := updateParityRand(t)
	cases := []updateParityCase{}
	add := func(text string) {
		// Go skips line breaks inside the text, and the header takes none
		want := "refused"
		if decoded, err := base64.StdEncoding.Strict().DecodeString(text); err == nil && !strings.ContainsAny(text, "\r\n") {
			want = updateParityHex(decoded)
		}
		cases = append(cases, updateParityCase{name: fmt.Sprintf("%q", text), line: "base64 " + updateParityHex([]byte(text)), want: want})
	}
	// RFC 4648 10
	for _, text := range []string{"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"} {
		add(text)
	}
	// wrong padding, set padding bits, whitespace and the url alphabet
	for _, text := range []string{"=", "==", "===", "====", "Z", "Zg", "Zg=", "Zh==", "Zm9=", "Zg==Zg==", "Z===", "Zg=v", "Zm9v\n", "Zm\n9v", "Zm9v ", " Zm9v", "-_-_", "Zm9v====", "\x00\x00\x00\x00", "\xff\xff\xff\xff"} {
		add(text)
	}
	const alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/="
	for i := range 1000 {
		text := []byte(base64.StdEncoding.EncodeToString(updateParityBytes(source, i%100)))
		add(string(text))
		if 0 < len(text) {
			changed := bytes.Clone(text)
			changed[source.Uint64()%uint64(len(text))] = alphabet[source.Uint64()%uint64(len(alphabet))]
			add(string(changed))
			changed[source.Uint64()%uint64(len(text))] = byte(source.Uint64())
			add(string(changed))
			add(string(text[:source.Uint64()%uint64(len(text))]))
		}
	}
	requireUpdateParity(t, cases)
}
