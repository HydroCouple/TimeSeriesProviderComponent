# Limits {#limits}

What the component does not do:

- Grids over latitude and longitude, and values on the layers of a mesh, are left
  out and named. One cell cut out of a grid can be read.
- It does not move values from one mesh to another. The elements must be those of
  the model it feeds, in the same order or with the same names, whichever the
  model goes by.
- It gives the value at a time, not the mean over a time step.
- It reads files only, no web services.
- CE-QUAL-W2 files with many lines per date, such as the wind sheltering file, are
  refused. A table of segments in the same layout as a series, such as the shading
  file, cannot be told from a series and is read as one.
