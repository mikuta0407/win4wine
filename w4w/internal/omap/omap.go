// Package omap is an insertion-ordered map, as a Python dict.
package omap

// Map keeps its keys in the order they were first set.
type Map[K comparable, V any] struct {
	keys   []K
	values map[K]V
}

// New makes an empty map.
func New[K comparable, V any]() *Map[K, V] {
	return &Map[K, V]{values: map[K]V{}}
}

// Set is d[k] = v: a new key goes at the end, an old one keeps its place.
func (m *Map[K, V]) Set(k K, v V) {
	if m.values == nil {
		m.values = map[K]V{}
	}
	if _, ok := m.values[k]; !ok {
		m.keys = append(m.keys, k)
	}
	m.values[k] = v
}

// Get is d.get(k).
func (m *Map[K, V]) Get(k K) (V, bool) {
	v, ok := m.values[k]
	return v, ok
}

// Has is k in d.
func (m *Map[K, V]) Has(k K) bool {
	_, ok := m.values[k]
	return ok
}

// SetDefault is d.setdefault(k, v).
func (m *Map[K, V]) SetDefault(k K, v V) V {
	if old, ok := m.values[k]; ok {
		return old
	}
	m.Set(k, v)
	return v
}

// Delete is d.pop(k, None) is not None.
func (m *Map[K, V]) Delete(k K) bool {
	if _, ok := m.values[k]; !ok {
		return false
	}
	delete(m.values, k)
	for i, key := range m.keys {
		if key == k {
			m.keys = append(m.keys[:i], m.keys[i+1:]...)
			break
		}
	}
	return true
}

// Keys are the keys in order.
func (m *Map[K, V]) Keys() []K { return m.keys }

// Len is len(d).
func (m *Map[K, V]) Len() int { return len(m.keys) }

// All iterates over the items in order: for k, v := range m.All().
func (m *Map[K, V]) All() func(yield func(K, V) bool) {
	return func(yield func(K, V) bool) {
		for _, k := range m.keys {
			if !yield(k, m.values[k]) {
				return
			}
		}
	}
}
