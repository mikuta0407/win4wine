# The w4w tool (w4w/), which has no dependencies
{ buildGoModule }:
buildGoModule {
  pname = "win4wine-w4w";
  version = "0";
  src = ../w4w;
  vendorHash = null;
  env.CGO_ENABLED = 0;
  # The tests need git, Wine and the rest of the checkout; CI runs them.
  doCheck = false;
}
