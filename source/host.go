package main

import "encoding/json"

// uiHost is whatever shows the page: the WebView2 window on Windows (main.go), or the Android app, which reads
// events from a queueHost. Every page event goes through send; quit closes the window or app.
type uiHost interface {
	send(kind string, payloadJSON []byte)
	quit()
	carState(busy bool) // a car action started (true) or finished (false); the Android app keeps itself alive meanwhile
}

// hostEvent is one item for the Android app: a page event, or "quit" / "busy" / "idle" for the app itself.
type hostEvent struct {
	Kind    string          `json:"kind"`
	Payload json.RawMessage `json:"payload"`
}

type queueHost struct{ events chan hostEvent }

func newQueueHost() *queueHost { return &queueHost{events: make(chan hostEvent, 256)} }

// push never blocks the action that emits: with nobody reading, the oldest event is dropped, the newest kept.
func (q *queueHost) push(ev hostEvent) {
	for {
		select {
		case q.events <- ev:
			return
		default:
			select {
			case <-q.events:
			default:
			}
		}
	}
}

func (q *queueHost) send(kind string, payloadJSON []byte) {
	q.push(hostEvent{Kind: kind, Payload: json.RawMessage(payloadJSON)})
}
func (q *queueHost) quit() { q.push(hostEvent{Kind: "quit"}) }
func (q *queueHost) carState(busy bool) {
	if busy {
		q.push(hostEvent{Kind: "busy"})
	} else {
		q.push(hostEvent{Kind: "idle"})
	}
}

// next blocks until there is an event.
func (q *queueHost) next() hostEvent { return <-q.events }
