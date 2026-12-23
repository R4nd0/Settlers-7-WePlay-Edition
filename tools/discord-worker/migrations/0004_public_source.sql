-- Which hosting grants came from one network, as a keyed digest that expires with the grant (five minutes).
-- One source holds only a few of the places; the address itself is never stored.
ALTER TABLE weplay_public_publishers ADD COLUMN source TEXT;
CREATE INDEX IF NOT EXISTS weplay_public_publisher_source ON weplay_public_publishers(source);
