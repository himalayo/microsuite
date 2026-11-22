package main

// Nitro's binary protocol over a WebSocket, as both this hotel and Arcturus's NitroWebsockets plugin speak it: each binary frame holds
// one or more packets, each [int32 length of the rest][int16 header][body]. Standard library only.

import (
	"bufio"
	"crypto/rand"
	"crypto/sha1"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"strings"
	"time"
)

// Incoming to the server: what the client sends.
const (
	inSecureLogin   = 2419
	inRequestCredit = 273
	inCreateRoom    = 2752
	inRoomEnter     = 2312
	inRoomEntryData = 2300
	inWalk          = 3320
	inTalk          = 1314
	inHotelView     = 105
)

// Outgoing from the server: what the client receives.
const (
	outSecureLoginOK = 2491
	outUserCredits   = 3475
	outRoomCreated   = 1304
	outRoomReady     = 2031
	outRoomHeightMap = 1301
	outRoomUsers     = 374
	outRoomStatus    = 1640
	outRoomTalk      = 1446
	outPing          = 3928
	inPong           = 2596
)

type Packet struct {
	Header uint16
	Body   []byte
}

// Writer builds a packet body.
type Writer struct{ b []byte }

func (w *Writer) I32(v int32) *Writer { w.b = binary.BigEndian.AppendUint32(w.b, uint32(v)); return w }
func (w *Writer) Str(s string) *Writer {
	w.b = binary.BigEndian.AppendUint16(w.b, uint16(len(s)))
	w.b = append(w.b, s...)
	return w
}

func encode(header uint16, body []byte) []byte {
	p := make([]byte, 6, 6+len(body))
	binary.BigEndian.PutUint32(p, uint32(2+len(body)))
	binary.BigEndian.PutUint16(p[4:], header)
	return append(p, body...)
}

// Reader reads a packet body; any read past the end sets err.
type Reader struct {
	b   []byte
	pos int
	err bool
}

func (r *Reader) I32() int32 {
	if r.pos+4 > len(r.b) {
		r.err = true
		return 0
	}
	v := int32(binary.BigEndian.Uint32(r.b[r.pos:]))
	r.pos += 4
	return v
}

func (r *Reader) Str() string {
	if r.pos+2 > len(r.b) {
		r.err = true
		return ""
	}
	n := int(binary.BigEndian.Uint16(r.b[r.pos:]))
	r.pos += 2
	if r.pos+n > len(r.b) {
		r.err = true
		return ""
	}
	s := string(r.b[r.pos : r.pos+n])
	r.pos += n
	return s
}

func (r *Reader) Bool() bool {
	if r.pos+1 > len(r.b) {
		r.err = true
		return false
	}
	r.pos++
	return r.b[r.pos-1] != 0
}

// Conn is a client WebSocket: masked frames out, unmasked frames in.
type Conn struct {
	c  net.Conn
	br *bufio.Reader
}

func dialWS(rawURL, origin string, timeout time.Duration) (*Conn, error) {
	u, err := url.Parse(rawURL)
	if err != nil {
		return nil, err
	}
	host := u.Host
	if u.Port() == "" {
		host += ":80"
	}
	c, err := net.DialTimeout("tcp", host, timeout)
	if err != nil {
		return nil, err
	}
	c.SetDeadline(time.Now().Add(timeout))
	keyRaw := make([]byte, 16)
	rand.Read(keyRaw)
	key := base64.StdEncoding.EncodeToString(keyRaw)
	path := u.RequestURI()
	req := fmt.Sprintf("GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"+
		"Sec-WebSocket-Version: 13\r\nOrigin: %s\r\n\r\n", path, u.Host, key, origin)
	if _, err := io.WriteString(c, req); err != nil {
		c.Close()
		return nil, err
	}
	br := bufio.NewReaderSize(c, 64<<10)
	resp, err := http.ReadResponse(br, nil)
	if err != nil {
		c.Close()
		return nil, err
	}
	h := sha1.Sum([]byte(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))
	if resp.StatusCode != 101 || !strings.EqualFold(resp.Header.Get("Sec-WebSocket-Accept"), base64.StdEncoding.EncodeToString(h[:])) {
		c.Close()
		return nil, fmt.Errorf("handshake: %s", resp.Status)
	}
	c.SetDeadline(time.Time{})
	return &Conn{c: c, br: br}, nil
}

func (w *Conn) writeFrame(opcode byte, payload []byte) error {
	n := len(payload)
	head := make([]byte, 0, 14+n)
	head = append(head, 0x80|opcode)
	switch {
	case n < 126:
		head = append(head, 0x80|byte(n))
	case n < 1<<16:
		head = append(head, 0x80|126)
		head = binary.BigEndian.AppendUint16(head, uint16(n))
	default:
		head = append(head, 0x80|127)
		head = binary.BigEndian.AppendUint64(head, uint64(n))
	}
	var mask [4]byte
	rand.Read(mask[:])
	head = append(head, mask[:]...)
	for i, b := range payload {
		head = append(head, b^mask[i&3])
	}
	_, err := w.c.Write(head)
	return err
}

// readMessage returns the next whole binary or text message, answering pings and joining fragments.
func (w *Conn) readMessage() ([]byte, error) {
	var msg []byte
	for {
		var h [2]byte
		if _, err := io.ReadFull(w.br, h[:]); err != nil {
			return nil, err
		}
		fin, opcode := h[0]&0x80 != 0, h[0]&15
		n := uint64(h[1] & 127)
		if n == 126 {
			var e [2]byte
			if _, err := io.ReadFull(w.br, e[:]); err != nil {
				return nil, err
			}
			n = uint64(binary.BigEndian.Uint16(e[:]))
		} else if n == 127 {
			var e [8]byte
			if _, err := io.ReadFull(w.br, e[:]); err != nil {
				return nil, err
			}
			n = binary.BigEndian.Uint64(e[:])
		}
		if h[1]&0x80 != 0 {
			return nil, errors.New("masked frame from the server")
		}
		if n > 16<<20 {
			return nil, errors.New("frame too large")
		}
		payload := make([]byte, n)
		if _, err := io.ReadFull(w.br, payload); err != nil {
			return nil, err
		}
		switch opcode {
		case 8:
			return nil, io.EOF
		case 9:
			if err := w.writeFrame(10, payload); err != nil {
				return nil, err
			}
			continue
		case 10:
			continue
		}
		msg = append(msg, payload...)
		if fin {
			return msg, nil
		}
	}
}

// packets splits a message into its packets.
func packets(msg []byte) ([]Packet, error) {
	var out []Packet
	for len(msg) > 0 {
		if len(msg) < 6 {
			return out, errors.New("short packet")
		}
		n := int(binary.BigEndian.Uint32(msg))
		if n < 2 || 4+n > len(msg) {
			return out, errors.New("bad packet length")
		}
		out = append(out, Packet{Header: binary.BigEndian.Uint16(msg[4:]), Body: msg[6 : 4+n]})
		msg = msg[4+n:]
	}
	return out, nil
}
