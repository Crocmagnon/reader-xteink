// Local HTTPS for reader-hub in the emulator, with throwaway CAs that only a TEST firmware trusts
// (mise run build-tls). Go's crypto/tls, as Caddy in front of the production reader-hub: same records
// (no max_fragment_length, so 16 KB records), same curves and suites. Stdlib only.
//
//	go run dev/tlstest.go ca                                  # dev/out/tls/ once: both chains, reader_hub_test_ca.h
//	go run dev/tlstest.go proxy [-chain rsa] <upstream> [addr] # HTTPS on addr (default 127.0.0.1:0) before upstream
//
// Two chains shaped as Let's Encrypt's, for 10.0.2.2 (the host as eink-qemu's guest sees it) and 127.0.0.1, both
// roots in the header as the firmware embeds ISRG Root X1 and X2:
//   - ecdsa (default; Caddy's default key): P-384 root (as X2), P-384 intermediate (as E7), P-256 leaf, every
//     signature ecdsa-with-SHA384 as Let's Encrypt's E intermediates sign;
//   - rsa (Caddy with key_type rsa2048): RSA-4096 root (as X1), RSA-2048 intermediate (as R11), RSA-2048 leaf,
//     sha256WithRSAEncryption.
package main

import (
	"crypto"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/rsa"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/pem"
	"flag"
	"fmt"
	"log"
	"math/big"
	"net"
	"net/http"
	"net/http/httputil"
	"net/url"
	"os"
	"path/filepath"
	"time"
)

const dir = "dev/out/tls"

func main() {
	if len(os.Args) == 2 && os.Args[1] == "ca" {
		makeCAs()
		return
	}
	if len(os.Args) > 2 && os.Args[1] == "proxy" {
		fs := flag.NewFlagSet("proxy", flag.ExitOnError)
		chain := fs.String("chain", "ecdsa", "ecdsa or rsa")
		must(fs.Parse(os.Args[2:]))
		if fs.NArg() == 1 || fs.NArg() == 2 {
			addr := "127.0.0.1:0"
			if fs.NArg() == 2 {
				addr = fs.Arg(1)
			}
			proxy(fs.Arg(0), addr, *chain)
			return
		}
	}
	log.Fatal("usage: go run dev/tlstest.go ca | proxy [-chain ecdsa|rsa] <upstream-url> [addr]")
}

type keyGen func() crypto.Signer

func ec(c elliptic.Curve) keyGen {
	return func() crypto.Signer { k, err := ecdsa.GenerateKey(c, rand.Reader); must(err); return k }
}

func rsaKey(bits int) keyGen {
	return func() crypto.Signer { k, err := rsa.GenerateKey(rand.Reader, bits); must(err); return k }
}

func makeCAs() {
	if _, err := os.Stat(filepath.Join(dir, "reader_hub_test_ca.h")); err == nil {
		fmt.Println(dir, "already has the CAs; delete it for new ones (and rebuild the TEST firmware)")
		return
	}
	ecRoot := makeChain("ecdsa", ec(elliptic.P384()), ec(elliptic.P384()), ec(elliptic.P256()), x509.ECDSAWithSHA384)
	rsaRoot := makeChain("rsa", rsaKey(4096), rsaKey(2048), rsaKey(2048), x509.SHA256WithRSA)
	// Included by src/readerhub/certs.h in place of the ISRG roots when READER_HUB_TEST_CA is defined.
	write("reader_hub_test_ca.h", []byte("// dev/tlstest.go's throwaway CAs: TEST firmware only (mise run build-tls).\n"+
		"constexpr char ROOT_CERTS[] = R\"PEM(\n"+string(ecRoot)+string(rsaRoot)+")PEM\";\n"))
	fmt.Println("wrote", dir)
}

// makeChain writes <name>/chain.pem (leaf, intermediate) and <name>/key.pem; returns the root's PEM.
func makeChain(name string, rootGen, interGen, leafGen keyGen, sig x509.SignatureAlgorithm) []byte {
	must(os.MkdirAll(filepath.Join(dir, name), 0o755))
	// The guest's clock comes from the host (--rtc now) or SNTP: an hour of slack, the leaf valid 90 days.
	now := time.Now().Add(-time.Hour)
	rootKey, root := issue(rootGen(), sig, &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test root " + name}, IsCA: true,
		KeyUsage: x509.KeyUsageCertSign, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(5, 0, 0),
	}, nil, nil)
	interKey, inter := issue(interGen(), sig, &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test intermediate " + name}, IsCA: true, MaxPathLenZero: true,
		KeyUsage: x509.KeyUsageCertSign | x509.KeyUsageDigitalSignature, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(3, 0, 0),
	}, root, rootKey)
	leafKey, leaf := issue(leafGen(), sig, &x509.Certificate{
		Subject: pkix.Name{CommonName: "10.0.2.2"},
		// wolfSSL's domain check reads DNS names only (no WOLFSSL_IP_ALT_NAME in the firmware): the IPs as both.
		DNSNames:    []string{"10.0.2.2", "127.0.0.1", "localhost"},
		IPAddresses: []net.IP{net.ParseIP("10.0.2.2"), net.ParseIP("127.0.0.1")},
		KeyUsage:    x509.KeyUsageDigitalSignature | x509.KeyUsageKeyEncipherment,
		ExtKeyUsage: []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},
		NotBefore:   now, NotAfter: now.AddDate(0, 0, 90),
	}, inter, interKey)
	write(filepath.Join(name, "chain.pem"), append(pemOf("CERTIFICATE", leaf.Raw), pemOf("CERTIFICATE", inter.Raw)...))
	der, err := x509.MarshalPKCS8PrivateKey(leafKey)
	must(err)
	write(filepath.Join(name, "key.pem"), pemOf("PRIVATE KEY", der))
	rootPEM := pemOf("CERTIFICATE", root.Raw)
	write(filepath.Join(name, "ca.pem"), rootPEM)
	return rootPEM
}

func issue(key crypto.Signer, sig x509.SignatureAlgorithm, tmpl, parent *x509.Certificate, parentKey crypto.Signer) (crypto.Signer, *x509.Certificate) {
	var err error
	tmpl.SerialNumber, err = rand.Int(rand.Reader, new(big.Int).Lsh(big.NewInt(1), 64))
	must(err)
	tmpl.SignatureAlgorithm = sig
	if parent == nil {
		parent, parentKey = tmpl, key
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, parent, key.Public(), parentKey)
	must(err)
	cert, err := x509.ParseCertificate(der)
	must(err)
	return key, cert
}

func proxy(upstream, addr, chain string) {
	target, err := url.Parse(upstream)
	must(err)
	cert, err := tls.LoadX509KeyPair(filepath.Join(dir, chain, "chain.pem"), filepath.Join(dir, chain, "key.pem"))
	must(err)
	ln, err := net.Listen("tcp", addr)
	must(err)
	// The guest's URL; scripts read this line.
	fmt.Printf("https://10.0.2.2:%d\n", ln.Addr().(*net.TCPAddr).Port)
	rp := httputil.NewSingleHostReverseProxy(target) // streams bodies, keeps connections alive
	srv := &http.Server{
		Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			start := time.Now()
			rp.ServeHTTP(w, r)
			log.Printf("%s %s %s", r.Method, r.URL.Path, time.Since(start).Round(time.Millisecond))
		}),
		TLSConfig: &tls.Config{Certificates: []tls.Certificate{cert}},
		ConnState: func(c net.Conn, s http.ConnState) {
			if s == http.StateNew {
				log.Printf("connection from %s", c.RemoteAddr())
			}
		},
	}
	log.Fatal(srv.ServeTLS(ln, "", ""))
}

func pemOf(kind string, der []byte) []byte {
	return pem.EncodeToMemory(&pem.Block{Type: kind, Bytes: der})
}

func write(name string, data []byte) { must(os.WriteFile(filepath.Join(dir, name), data, 0o600)) }

func must(err error) {
	if err != nil {
		log.Fatal(err)
	}
}
