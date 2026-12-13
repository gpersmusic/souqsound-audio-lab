-- The six SouqSound instruments join the plugins: they can be bought on their own once
-- released, and a plugin signs in with its own id.
alter table audiolab.plugin_purchases drop constraint if exists plugin_purchases_product_check;
alter table audiolab.plugin_purchases add constraint plugin_purchases_product_check check (product in (
  'bundle', 'master', 'mix_doctor', 'room', 'vocal_styles', 'keys', 'beats', 'strings', 'chop', 'synth', 'pads'));

alter table audiolab.plugin_auth_codes drop constraint if exists plugin_auth_codes_plugin_check;
alter table audiolab.plugin_auth_codes add constraint plugin_auth_codes_plugin_check check (plugin in (
  'master', 'mix_doctor', 'room', 'vocal_styles', 'keys', 'beats', 'strings', 'chop', 'synth', 'pads'));
