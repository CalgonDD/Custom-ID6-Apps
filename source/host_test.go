package main

import "testing"

func TestEmitSendsKindAndPayloadToTheHost(t *testing.T) {
	a := &app{w: newQueueHost()}
	a.emit("progress", map[string]string{"Text": "hi"})
	ev := a.w.(*queueHost).next()
	if ev.Kind != "progress" || string(ev.Payload) != `{"Text":"hi"}` {
		t.Fatalf("got %q %s", ev.Kind, ev.Payload)
	}
}

func TestQuitReachesTheHost(t *testing.T) {
	a := &app{w: newQueueHost()}
	if ok, err := a.quit(); !ok || err != nil {
		t.Fatalf("quit = %v, %v", ok, err)
	}
	if ev := a.w.(*queueHost).next(); ev.Kind != "quit" {
		t.Fatalf("got %q, want quit", ev.Kind)
	}
}

func TestAFullQueueKeepsTheNewestEvent(t *testing.T) {
	q := newQueueHost()
	for i := 0; i < cap(q.events)+5; i++ {
		q.send("progress", []byte(`1`))
	}
	q.send("last", []byte(`2`))
	var ev hostEvent
	for len(q.events) > 0 {
		ev = q.next()
	}
	if ev.Kind != "last" {
		t.Fatalf("newest event lost, last was %q", ev.Kind)
	}
}

func TestCarStateIsReportedAroundACarAction(t *testing.T) {
	q := newQueueHost()
	a := &app{w: q}
	done := make(chan struct{})
	if !a.withCar(func() { close(done) }) {
		t.Fatal("withCar refused")
	}
	<-done
	if first, second := q.next().Kind, q.next().Kind; first != "busy" || second != "idle" {
		t.Fatalf("got %q then %q, want busy then idle", first, second)
	}
}
