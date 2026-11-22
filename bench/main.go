// bench: a load test for any hotel that speaks Nitro's protocol over WebSocket: this repo's server, or Arcturus with its
// NitroWebsockets plugin. It drives both the same way and reports the same numbers:
//
//	login   every user connects and logs in (at -login-rate a second); time to SecureLoginOK, then to the answer of a credits
//	        request, which shows the login was fully handled
//	rooms   one user in each -room-size creates a room; everyone enters theirs; time from RoomEnter to the RoomUsers that lists them
//	idle    everyone stands in their room, for -idle
//	chat    everyone talks every -talk-every (each from a random start), for -chat: how long each message takes to reach each
//	        user in the room, and how many never arrive
//	walk    chat as above, and everyone also walks to a random tile every -walk-every, for -walk: the gaps between the
//	        RoomUserStatus packets each walking user gets (the room tick, ideally 500 ms), and chat latency under that load
//
// For each phase it also samples the CPU and resident memory of the processes given with -pid. Tickets: with -register, each user
// benchN registers (or, when taken, logs in) through this hotel's /api/register with the password in $BENCH_PASSWORD; with
// -tickets PREFIX, user N's SSO ticket is PREFIX+N, already in Arcturus's users table.
package main

import (
	"bytes"
	"encoding/json"
	"flag"
	"fmt"
	"math/rand"
	"net/http"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

var (
	flagWS        = flag.String("ws", "ws://127.0.0.1:8080/hotel", "the hotel's WebSocket")
	flagOrigin    = flag.String("origin", "http://localhost", "Origin header (Arcturus's websockets.whitelist checks it)")
	flagRegister  = flag.String("register", "", "this hotel's HTTP base URL: users register or log in there (password: $BENCH_PASSWORD)")
	flagTickets   = flag.String("tickets", "", "SSO ticket prefix: user N's ticket is PREFIX+N (Arcturus)")
	flagUsers     = flag.Int("users", 50, "users")
	flagFirst     = flag.Int("first", 1, "number of the first user, benchFIRST")
	flagRoomSize  = flag.Int("room-size", 25, "users per room")
	flagModel     = flag.String("model", "model_a", "room model")
	flagLoginRate = flag.Float64("login-rate", 50, "logins started per second")
	flagIdle      = flag.Duration("idle", 10*time.Second, "idle phase")
	flagChat      = flag.Duration("chat", 30*time.Second, "chat phase")
	flagWalk      = flag.Duration("walk", 30*time.Second, "walk and chat phase")
	flagTalkEvery = flag.Duration("talk-every", 2*time.Second, "each user talks this often (both hotels mute faster than ~1 a second)")
	flagWalkEvery = flag.Duration("walk-every", 2*time.Second, "each user picks a new tile this often")
	flagTimeout   = flag.Duration("timeout", 20*time.Second, "longest wait for any one answer")
	flagJSON      = flag.String("json", "", "also write the results here")
	flagLabel     = flag.String("label", "", "a name for this run, in the results")
	pids          pidFlags
)

type pidFlags []namedPid
type namedPid struct {
	name string
	pid  int
}

func (p *pidFlags) String() string { return fmt.Sprint(*p) }
func (p *pidFlags) Set(v string) error {
	name, num, ok := strings.Cut(v, "=")
	pid, err := strconv.Atoi(num)
	if !ok || err != nil {
		return fmt.Errorf("want NAME=PID")
	}
	*p = append(*p, namedPid{name, pid})
	return nil
}

// ---- clients ----

type Room struct {
	id      int32
	members []*Client
	mu      sync.Mutex
	tiles   [][2]int32 // walkable tiles, from the heightmap, without the door: both hotels send a user who walks onto it away
	door    *[2]int32
}

func (r *Room) setDoor(x, y int32) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.door != nil {
		return
	}
	r.door = &[2]int32{x, y}
	r.removeDoor()
}

// removeDoor takes the door out of tiles, once both are known.
func (r *Room) removeDoor() {
	if r.door == nil {
		return
	}
	for i, t := range r.tiles {
		if t == *r.door {
			r.tiles = append(r.tiles[:i], r.tiles[i+1:]...)
			return
		}
	}
}

type Client struct {
	n    int // benchN
	name string
	ws   *Conn
	wmu  sync.Mutex
	mu   sync.Mutex
	wait map[uint16]chan Packet // one answer each: expect
	subs map[uint16]chan Packet // every packet with the header, while subscribed
	room *Room

	lastStatus time.Time // the last RoomUserStatus, for the walk phase's gaps
	recent     []uint16  // the last headers received, shown when a step fails
	dead       atomic.Bool
}

func (c *Client) send(header uint16, w *Writer) error {
	var body []byte
	if w != nil {
		body = w.b
	}
	c.wmu.Lock()
	defer c.wmu.Unlock()
	err := c.ws.writeFrame(2, encode(header, body))
	if err == nil {
		stats.sentPackets.Add(1)
	}
	return err
}

// expect registers interest in the next packet with this header; call it before sending what it answers.
func (c *Client) expect(header uint16) chan Packet {
	ch := make(chan Packet, 1)
	c.mu.Lock()
	c.wait[header] = ch
	c.mu.Unlock()
	return ch
}

func (c *Client) subscribe(header uint16) chan Packet {
	ch := make(chan Packet, 256)
	c.mu.Lock()
	c.subs[header] = ch
	c.mu.Unlock()
	return ch
}

func (c *Client) unsubscribe(header uint16) {
	c.mu.Lock()
	delete(c.subs, header)
	c.mu.Unlock()
}

func await(ch chan Packet) (Packet, bool) {
	select {
	case p := <-ch:
		return p, true
	case <-time.After(*flagTimeout):
		return Packet{}, false
	}
}

func (c *Client) readLoop() {
	for {
		msg, err := c.ws.readMessage()
		if err != nil {
			if !c.dead.Swap(true) && !stopping.Load() {
				stats.disconnects.Add(1)
			}
			return
		}
		now := time.Now()
		stats.recvBytes.Add(int64(len(msg)))
		ps, err := packets(msg)
		if err != nil {
			stats.badPackets.Add(1)
		}
		for _, p := range ps {
			stats.recvPackets.Add(1)
			c.handle(p, now)
		}
	}
}

func (c *Client) handle(p Packet, now time.Time) {
	c.mu.Lock()
	if len(c.recent) == 16 {
		c.recent = c.recent[1:]
	}
	c.recent = append(c.recent, p.Header)
	c.mu.Unlock()
	switch p.Header {
	case outPing:
		go c.send(inPong, nil)
	case outRoomTalk:
		r := &Reader{b: p.Body}
		r.I32()
		text := r.Str()
		if v, ok := sentAt.Load(text); ok {
			stats.chat(now.Sub(v.(time.Time)))
		}
	case outRoomStatus:
		// Packets less than 50 ms apart count as one tick's: a hotel may send a tick's statuses in several packets.
		if phase.Load() == phaseWalk {
			if gap := now.Sub(c.lastStatus); c.lastStatus.IsZero() || gap >= 50*time.Millisecond {
				if !c.lastStatus.IsZero() {
					stats.statusGap(gap)
				}
				c.lastStatus = now
			}
		} else {
			c.lastStatus = time.Time{}
		}
	}
	c.mu.Lock()
	ch, ok := c.wait[p.Header]
	if ok {
		delete(c.wait, p.Header)
	}
	sub := c.subs[p.Header]
	c.mu.Unlock()
	if ok {
		ch <- p
	}
	if sub != nil {
		select {
		case sub <- p:
		default:
		}
	}
}

// ---- results ----

const (
	phaseNone = iota
	phaseWalk
)

var (
	phase    atomic.Int32
	stopping atomic.Bool
	sentAt   sync.Map // chat text -> when it was sent
	stats    = newStats()
)

type Stats struct {
	mu          sync.Mutex
	chatMs      []float64
	statusMs    []float64
	sentPackets atomic.Int64
	recvPackets atomic.Int64
	recvBytes   atomic.Int64
	badPackets  atomic.Int64
	disconnects atomic.Int64
}

func newStats() *Stats { return &Stats{} }

func (s *Stats) chat(d time.Duration) {
	s.mu.Lock()
	s.chatMs = append(s.chatMs, float64(d.Microseconds())/1000)
	s.mu.Unlock()
}

func (s *Stats) statusGap(d time.Duration) {
	s.mu.Lock()
	s.statusMs = append(s.statusMs, float64(d.Microseconds())/1000)
	s.mu.Unlock()
}

// take returns and clears the latency samples.
func (s *Stats) take() (chat, status []float64) {
	s.mu.Lock()
	defer s.mu.Unlock()
	chat, status = s.chatMs, s.statusMs
	s.chatMs, s.statusMs = nil, nil
	return
}

type PhaseResult struct {
	Name       string             `json:"name"`
	Seconds    float64            `json:"seconds"`
	OK         int                `json:"ok,omitempty"`
	Failed     int                `json:"failed,omitempty"`
	Latency    map[string]Summary `json:"latency_ms,omitempty"`
	Chat       *ChatResult        `json:"chat,omitempty"`
	StatusGap  *Summary           `json:"status_gap_ms,omitempty"`
	PacketsIn  float64            `json:"packets_in_per_s"`
	PacketsOut float64            `json:"packets_out_per_s"`
	KBIn       float64            `json:"kb_in_per_s"`
	Procs      []ProcResult       `json:"procs,omitempty"`
}

type ChatResult struct {
	Sent      int     `json:"sent"`
	Expected  int     `json:"expected_deliveries"`
	Delivered int     `json:"delivered"`
	Lost      float64 `json:"lost_percent"`
	Latency   Summary `json:"latency_ms"`
}

// ---- the run ----

func main() {
	flag.Var(&pids, "pid", "NAME=PID of a server process to sample (repeatable)")
	flag.Parse()
	if (*flagRegister == "") == (*flagTickets == "") {
		fmt.Fprintln(os.Stderr, "give one of -register or -tickets")
		os.Exit(2)
	}
	interrupted := make(chan os.Signal, 1)
	signal.Notify(interrupted, os.Interrupt)
	go func() { <-interrupted; stopping.Store(true); fmt.Fprintln(os.Stderr, "interrupted"); os.Exit(130) }()

	run := Run{Label: *flagLabel, Users: *flagUsers, RoomSize: *flagRoomSize, Model: *flagModel, Started: time.Now().UTC().Format(time.RFC3339)}
	sampler := startSampler(pids)

	clients, res := phaseLogin(sampler)
	run.add(res)
	if len(clients) == 0 {
		run.finish()
		os.Exit(1)
	}
	rooms, res := phaseRooms(sampler, clients)
	run.add(res)
	run.add(phaseQuiet(sampler, "idle", *flagIdle))
	run.add(phaseTalk(sampler, rooms, "chat", *flagChat, false))
	run.add(phaseTalk(sampler, rooms, "walk+chat", *flagWalk, true))
	run.Disconnects = int(stats.disconnects.Load())
	run.BadPackets = int(stats.badPackets.Load())

	stopping.Store(true)
	for _, c := range clients {
		c.ws.c.Close()
	}
	logoutAll(clients)
	run.finish()
}

type Run struct {
	Label       string        `json:"label,omitempty"`
	Users       int           `json:"users"`
	RoomSize    int           `json:"room_size"`
	Model       string        `json:"model"`
	Started     string        `json:"started"`
	Phases      []PhaseResult `json:"phases"`
	Disconnects int           `json:"unexpected_disconnects"`
	BadPackets  int           `json:"malformed_messages"`
}

func (r *Run) add(p PhaseResult) {
	r.Phases = append(r.Phases, p)
	printPhase(p)
}

func (r *Run) finish() {
	fmt.Printf("unexpected disconnects %d, malformed messages %d\n", r.Disconnects, r.BadPackets)
	if *flagJSON != "" {
		b, _ := json.MarshalIndent(r, "", "  ")
		if err := os.WriteFile(*flagJSON, b, 0o644); err != nil {
			fmt.Fprintln(os.Stderr, err)
		}
	}
}

// measure runs fn as a phase: the packet rates and process samples over its time.
func measure(s *Sampler, name string, fn func(*PhaseResult)) PhaseResult {
	res := PhaseResult{Name: name}
	in0, out0, b0 := stats.recvPackets.Load(), stats.sentPackets.Load(), stats.recvBytes.Load()
	s.mark()
	t0 := time.Now()
	fn(&res)
	res.Seconds = time.Since(t0).Seconds()
	res.Procs = s.since()
	res.PacketsIn = float64(stats.recvPackets.Load()-in0) / res.Seconds
	res.PacketsOut = float64(stats.sentPackets.Load()-out0) / res.Seconds
	res.KBIn = float64(stats.recvBytes.Load()-b0) / 1024 / res.Seconds
	return res
}

func ticketFor(n int) (string, error) {
	if *flagTickets != "" {
		return *flagTickets + strconv.Itoa(n), nil
	}
	name := "bench" + strconv.Itoa(n)
	body, _ := json.Marshal(map[string]any{"username": name, "password": os.Getenv("BENCH_PASSWORD")})
	for _, path := range []string{"/api/register", "/api/login"} {
		resp, err := http.Post(*flagRegister+path, "application/json", bytes.NewReader(body))
		if err != nil {
			return "", err
		}
		var out struct {
			Token string `json:"token"`
			Error string `json:"error"`
		}
		json.NewDecoder(resp.Body).Decode(&out)
		resp.Body.Close()
		if out.Token != "" {
			return out.Token, nil
		}
		if path == "/api/register" && resp.StatusCode == 409 {
			continue // registered by an earlier run: log in
		}
		return "", fmt.Errorf("%s: %d %s", path, resp.StatusCode, out.Error)
	}
	return "", fmt.Errorf("no token")
}

var tokens sync.Map // user number -> this hotel's session token, for logging out at the end

func logoutAll(clients []*Client) {
	if *flagRegister == "" {
		return
	}
	for _, c := range clients {
		if t, ok := tokens.Load(c.n); ok {
			req, _ := http.NewRequest("POST", *flagRegister+"/api/logout", nil)
			req.Header.Set("Authorization", "Bearer "+t.(string))
			if resp, err := http.DefaultClient.Do(req); err == nil {
				resp.Body.Close()
			}
		}
	}
}

func phaseLogin(s *Sampler) ([]*Client, PhaseResult) {
	var clients []*Client
	res := measure(s, "login", func(res *PhaseResult) {
		var mu sync.Mutex
		var wg sync.WaitGroup
		var apiMs, loginMs, readyMs []float64
		gap := time.Duration(float64(time.Second) / *flagLoginRate)
		for i := 0; i < *flagUsers; i++ {
			n := *flagFirst + i
			wg.Add(1)
			go func() {
				defer wg.Done()
				c, api, login, ready, err := connect(n)
				mu.Lock()
				defer mu.Unlock()
				if err != nil {
					res.Failed++
					fmt.Fprintf(os.Stderr, "bench%d: %v\n", n, err)
					return
				}
				res.OK++
				clients = append(clients, c)
				if *flagRegister != "" {
					apiMs = append(apiMs, ms(api))
				}
				loginMs = append(loginMs, ms(login))
				readyMs = append(readyMs, ms(ready))
			}()
			time.Sleep(gap)
		}
		wg.Wait()
		res.Latency = map[string]Summary{"secure_login_ok": summarize(loginMs), "credits_answered": summarize(readyMs)}
		if len(apiMs) > 0 {
			res.Latency["http_register_or_login"] = summarize(apiMs)
		}
	})
	// Rooms are filled in user order.
	sortClients(clients)
	return clients, res
}

// connect gets user n a ticket and logs in: how long the ticket took (this hotel's HTTP API), the SecureLoginOK, and the credits.
func connect(n int) (*Client, time.Duration, time.Duration, time.Duration, error) {
	t0 := time.Now()
	ticket, err := ticketFor(n)
	if err != nil {
		return nil, 0, 0, 0, err
	}
	api := time.Since(t0)
	if *flagRegister != "" {
		tokens.Store(n, ticket)
	}
	ws, err := dialWS(*flagWS, *flagOrigin, *flagTimeout)
	if err != nil {
		return nil, 0, 0, 0, err
	}
	c := &Client{n: n, name: "bench" + strconv.Itoa(n), ws: ws, wait: map[uint16]chan Packet{}, subs: map[uint16]chan Packet{}}
	go c.readLoop()
	t1 := time.Now()
	ok := c.expect(outSecureLoginOK)
	if err := c.send(inSecureLogin, (&Writer{}).Str(ticket)); err != nil {
		return nil, 0, 0, 0, err
	}
	if _, got := await(ok); !got {
		ws.c.Close()
		return nil, 0, 0, 0, fmt.Errorf("no SecureLoginOK")
	}
	login := time.Since(t1)
	credits := c.expect(outUserCredits)
	c.send(inRequestCredit, nil)
	if _, got := await(credits); !got {
		ws.c.Close()
		return nil, 0, 0, 0, fmt.Errorf("no UserCredits")
	}
	return c, api, login, time.Since(t1), nil
}

func phaseRooms(s *Sampler, clients []*Client) ([]*Room, PhaseResult) {
	var rooms []*Room
	res := measure(s, "rooms", func(res *PhaseResult) {
		size := *flagRoomSize
		var createMs, enterMs []float64
		var mu sync.Mutex
		var wg sync.WaitGroup
		for start := 0; start < len(clients); start += size {
			group := clients[start:min(start+size, len(clients))]
			owner := group[0]
			created := owner.expect(outRoomCreated)
			t0 := time.Now()
			owner.send(inCreateRoom, (&Writer{}).Str(fmt.Sprintf("bench %d", owner.n)).Str("bench").Str(*flagModel).
				I32(1).I32(int32(max(size, 10))).I32(0))
			p, ok := await(created)
			if !ok {
				res.Failed += len(group)
				fmt.Fprintf(os.Stderr, "bench%d: no RoomCreated\n", owner.n)
				continue
			}
			createMs = append(createMs, ms(time.Since(t0)))
			room := &Room{id: (&Reader{b: p.Body}).I32()}
			rooms = append(rooms, room)
			// The owner enters first, as Nitro does on RoomCreated; then everyone else at once. (Arcturus loads a room on its first
			// entry, and entries that race that load are dropped without an answer.)
			for i, c := range group {
				if i == 1 {
					wg.Wait()
				}
				wg.Add(1)
				go func() {
					defer wg.Done()
					d, err := enter(c, room)
					mu.Lock()
					defer mu.Unlock()
					if err != nil {
						res.Failed++
						c.mu.Lock()
						fmt.Fprintf(os.Stderr, "%s: %v (last received %v)\n", c.name, err, c.recent)
						c.mu.Unlock()
						return
					}
					res.OK++
					room.members = append(room.members, c)
					enterMs = append(enterMs, ms(d))
				}()
			}
			wg.Wait()
		}
		res.Latency = map[string]Summary{"create_room": summarize(createMs), "enter_room": summarize(enterMs)}
	})
	return rooms, res
}

func enter(c *Client, room *Room) (time.Duration, error) {
	t0 := time.Now()
	ready := c.expect(outRoomReady)
	c.send(inRoomEnter, (&Writer{}).I32(room.id).Str(""))
	if _, ok := await(ready); !ok {
		return 0, fmt.Errorf("no RoomReady")
	}
	heightmap := c.expect(outRoomHeightMap)
	users := c.subscribe(outRoomUsers) // once for those already in the room, and once for oneself, in either order
	defer c.unsubscribe(outRoomUsers)
	c.send(inRoomEntryData, nil)
	if p, ok := await(heightmap); ok {
		room.mu.Lock()
		if room.tiles == nil {
			parseHeightmap(room, p)
			room.removeDoor()
		}
		room.mu.Unlock()
	}
	timeout := time.After(*flagTimeout)
	for {
		select {
		case p := <-users:
			r := &Reader{b: p.Body}
			for i, k := 0, r.I32(); i < int(k) && !r.err; i++ {
				r.I32()
				if r.Str() == c.name {
					r.Str() // motto
					r.Str() // figure
					r.I32() // room index
					x, y := r.I32(), r.I32()
					room.setDoor(x, y) // everyone enters on the door
					c.room = room
					return time.Since(t0), nil
				}
				skipRoomUser(r)
			}
		case <-timeout:
			return 0, fmt.Errorf("not listed in RoomUsers")
		}
	}
}

// skipRoomUser skips the rest of a RoomUsers entry after its id and name, as Nitro's RoomUnitParser reads it.
func skipRoomUser(r *Reader) {
	r.Str() // motto
	r.Str() // figure
	r.I32() // room index
	r.I32() // x
	r.I32() // y
	r.Str() // z
	r.I32() // direction
	t := r.I32()
	switch t {
	case 1: // a user
		r.Str()  // gender
		r.I32()  // group id
		r.I32()  // group status
		r.Str()  // group name
		r.Str()  // swim figure
		r.I32()  // achievement score
		r.Bool() // moderator
	case 2: // a pet
		r.I32()
		r.I32()
		r.Str()
		r.I32()
		r.Bool()
		r.Bool()
		r.Bool()
		r.Bool()
		r.Bool()
		r.Bool()
		r.I32()
		r.Str()
	case 4: // a bot
		r.Str()
		r.I32()
		r.Str()
		for i, k := 0, r.I32(); i < int(k) && !r.err; i++ {
			r.I32() // skills are shorts in Nitro; bots are not in these rooms
		}
	}
}

// RoomHeightMap: [bool][int32 wall height][str relative map, rows split by \r, 'x' for no tile]
func parseHeightmap(room *Room, p Packet) {
	r := &Reader{b: p.Body}
	r.Bool()
	r.I32()
	rows := strings.Split(strings.TrimRight(r.Str(), "\r\n"), "\r")
	for y, row := range rows {
		row = strings.Trim(row, "\n")
		for x, ch := range row {
			if ch != 'x' && ch != 'X' {
				room.tiles = append(room.tiles, [2]int32{int32(x), int32(y)})
			}
		}
	}
}

func phaseQuiet(s *Sampler, name string, d time.Duration) PhaseResult {
	return measure(s, name, func(*PhaseResult) { time.Sleep(d) })
}

func phaseTalk(s *Sampler, rooms []*Room, name string, d time.Duration, walk bool) PhaseResult {
	stats.take()
	if walk {
		phase.Store(phaseWalk)
		defer phase.Store(phaseNone)
	}
	var sent, expected atomic.Int64
	res := measure(s, name, func(res *PhaseResult) {
		deadline := time.Now().Add(d)
		var wg sync.WaitGroup
		for _, room := range rooms {
			for _, c := range room.members {
				wg.Add(1)
				go func() {
					defer wg.Done()
					rng := rand.New(rand.NewSource(int64(c.n)))
					talkAt := time.Now().Add(time.Duration(rng.Int63n(int64(*flagTalkEvery))))
					walkAt := time.Now().Add(time.Duration(rng.Int63n(int64(*flagWalkEvery))))
					seq := 0
					for {
						next := talkAt
						if walk && walkAt.Before(next) {
							next = walkAt
						}
						if next.After(deadline) {
							return
						}
						time.Sleep(time.Until(next))
						if c.dead.Load() {
							return
						}
						if !next.Before(talkAt) {
							seq++
							text := fmt.Sprintf("b %d %d", c.n, seq)
							sentAt.Store(text, time.Now())
							if c.send(inTalk, (&Writer{}).Str(text).I32(0)) == nil {
								sent.Add(1)
								expected.Add(int64(len(room.members)))
							}
							talkAt = talkAt.Add(*flagTalkEvery)
						} else {
							if len(room.tiles) > 0 {
								t := room.tiles[rng.Intn(len(room.tiles))]
								c.send(inWalk, (&Writer{}).I32(t[0]).I32(t[1]))
							}
							walkAt = walkAt.Add(*flagWalkEvery)
						}
					}
				}()
			}
		}
		wg.Wait()
		time.Sleep(2 * time.Second) // the last messages' deliveries
	})
	chat, status := stats.take()
	res.Chat = &ChatResult{Sent: int(sent.Load()), Expected: int(expected.Load()), Delivered: len(chat), Latency: summarize(chat)}
	if res.Chat.Expected > 0 {
		res.Chat.Lost = 100 * float64(res.Chat.Expected-res.Chat.Delivered) / float64(res.Chat.Expected)
	}
	if walk {
		sum := summarize(status)
		res.StatusGap = &sum
	}
	sentAt.Clear()
	return res
}

func ms(d time.Duration) float64 { return float64(d.Microseconds()) / 1000 }
